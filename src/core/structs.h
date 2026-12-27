/**
 * @file structs.h                                 Part of LuminariMUD
 * Core structures used within the core mud code.
 *
 * Part of the core tbaMUD source code distribution, which is a derivative
 * of, and continuation of, CircleMUD.
 *
 * All rights reserved.  See license for complete information.
 * Copyright (C) 1993, 94 by the Trustees of the Johns Hopkins University
 * CircleMUD is based on DikuMUD, Copyright (C) 1990, 1991.
 */
#ifndef _STRUCTS_H_
#define _STRUCTS_H_

#include <inttypes.h> /* for PRIu32 and SCNu32 */
#include <stdint.h>   /* for int32_t and uint32_t */
#include <time.h>     /* for time_t */
#include <stddef.h>   /* for size_t */
#include "bool.h"     /* for bool */
#include "events/event_handle.h"
#include "events/domain_event_types.h"
#include "net/protocol.h" /* Kavir Plugin*/
#include "lists.h"

/* Local configuration copied from campaign.example.h. */
#include "config/campaign.h"

/* You will need to add a mud_options.h file that contains the various
 * options which must be defined in the code to work properly. You can make a
 * copy of the mud_options.example.h file to get started. */
#include "config/mud_options.h"

// You will need to have a vnums.h file. You can make a copy of vnums.example.h
// and change the vnums as needed. This ensures all of the vnums used by the
// code are defined in one place, so you can review and change them easily.
#include "config/vnums.h"

struct combat_encounter_data;
struct combat_encounter_participant;
struct ready_action;

/** Intended use of this macro is to allow external packages to work with a
 * variety of versions without modifications.  For instance, an IS_CORPSE()
 * macro was introduced in pl13.  Any future code add-ons could take into
 * account the version and supply their own definition for the macro if used
 * on an older version. You are supposed to compare this with the macro
 * LUMINARIMUD_VERSION() in utils.h.
 * It is read as Major/Minor/Patchlevel - MMmmPP (hex values)
 * Current: 0x03071C = 3.7.28 (corresponds to display version 2.5063-beta)
 * See also: src/core/constants.c (luminari_version string) */
#define _LUMINARIMUD 0x03071C

/** If you want equipment to be automatically equipped to the same place
 * it was when players rented, set the define below to 1 because
 * TRUE/FALSE aren't defined yet. */
#define USE_AUTOEQ 1

/* preamble */
/** Use fixed-width data types for virtual and real numbers. Unsigned indexes
 * reserve UINT32_MAX as the common invalid sentinel and support every lower
 * value without depending on the host width of int.
 * 0 = use signed indexes; 1 = use unsigned indexes */
#define CIRCLE_UNSIGNED_INDEX 1

#if CIRCLE_UNSIGNED_INDEX
typedef uint32_t IDXTYPE;       /**< Fixed-width type for virtual and real indexes. */
#define IDXTYPE_MAX UINT32_MAX  /**< Used for compatibility checks. */
#define IDXTYPE_MIN UINT32_C(0) /**< Used for compatibility checks. */
#define NOWHERE ((IDXTYPE)~0)   /**< Sets to UINT32_MAX, or -1 */
#define NOTHING ((IDXTYPE)~0)   /**< Sets to UINT32_MAX, or -1 */
#define NOBODY ((IDXTYPE)~0)    /**< Sets to UINT32_MAX, or -1 */
#define NOFLAG ((IDXTYPE)~0)    /**< Sets to UINT32_MAX, or -1 */
#define PRI_IDX PRIu32          /**< printf conversion for an index. */
#define SCN_IDX SCNu32          /**< scanf conversion for an index. */
#else
typedef int32_t IDXTYPE; /**< Fixed-width type for virtual and real indexes. */
#define IDXTYPE_MAX INT32_MAX   /**< Used for compatibility checks. */
#define IDXTYPE_MIN INT32_MIN   /**< Used for compatibility checks. */
#define NOWHERE ((IDXTYPE) - 1) /**< nil reference for rooms */
#define NOTHING ((IDXTYPE) - 1) /**< nil reference for objects */
#define NOBODY ((IDXTYPE) - 1)  /**< nil reference for mobiles  */
#define NOFLAG ((IDXTYPE) - 1)  /**< nil reference for flags   */
#define PRI_IDX PRId32          /**< printf conversion for an index. */
#define SCN_IDX SCNd32          /**< scanf conversion for an index. */
#endif

/** Function macro for the mob, obj and room special functions */
#define SPECIAL_DECL(name) int(name)(struct char_data * ch, void *me, int cmd, const char *argument)

#define SPECIAL(name)                                                                              \
  static int impl_##name##_(struct char_data *ch, void *me, int cmd, char *argument);              \
  int(name)(struct char_data * ch, void *me, int cmd, const char *argument)                        \
  {                                                                                                \
    PERF_PROF_ENTER(pr_, #name);                                                                   \
    int rtn;                                                                                       \
    if (!argument)                                                                                 \
    {                                                                                              \
      rtn = impl_##name##_(ch, me, cmd, NULL);                                                     \
    }                                                                                              \
    else                                                                                           \
    {                                                                                              \
      char arg_buf[MAX_INPUT_LENGTH];                                                              \
      strlcpy(arg_buf, argument, sizeof(arg_buf));                                                 \
      rtn = impl_##name##_(ch, me, cmd, arg_buf);                                                  \
    }                                                                                              \
    PERF_PROF_EXIT(pr_);                                                                           \
    return rtn;                                                                                    \
  }                                                                                                \
  static int impl_##name##_(struct char_data *ch __attribute__((unused)),                          \
                            void *me __attribute__((unused)), int cmd __attribute__((unused)),     \
                            char *argument __attribute__((unused)))

/* room-related defines */
/* The cardinal directions: used as index to room_data.dir_option[] */
#define NORTH 0     /**< The direction north */
#define EAST 1      /**< The direction east */
#define SOUTH 2     /**< The direction south */
#define WEST 3      /**< The direction west */
#define UP 4        /**< The direction up */
#define DOWN 5      /**< The direction down */
#define NORTHWEST 6 /**< The direction north-west */
#define NORTHEAST 7 /**< The direction north-east */
#define SOUTHEAST 8 /**< The direction south-east */
#define SOUTHWEST 9 /**< The direction south-west */
/** Total number of directions available to move in. BEFORE CHANGING THIS, make
 * sure you change every other direction and movement based item that this will
 * impact. */

#define NUM_OF_DIRS 10
#define NUM_OF_INGAME_DIRS 6


/* ============================================================================ */
/* COMPREHENSIVE TRAP SYSTEM - Based on NWN Mechanics                          */
/* ============================================================================ */

/* Trap Trigger Types - How the trap is activated */
#define TRAP_TRIGGER_LEAVE_ROOM 0       /* Leaving the room */
#define TRAP_TRIGGER_OPEN_DOOR 1        /* Opening a door */
#define TRAP_TRIGGER_UNLOCK_DOOR 2      /* Unlocking a door */
#define TRAP_TRIGGER_OPEN_CONTAINER 3   /* Opening a container */
#define TRAP_TRIGGER_UNLOCK_CONTAINER 4 /* Unlocking a container */
#define TRAP_TRIGGER_GET_OBJECT 5       /* Taking object from container */
#define NUM_TRAP_TRIGGERS 6

/* Trap Types - Based on NWN trap system */
#define TRAP_TYPE_ACID_BLOB 0   /* Acid damage + paralysis */
#define TRAP_TYPE_ACID_SPLASH 1 /* Acid damage only */
#define TRAP_TYPE_ELECTRICAL 2  /* Lightning/electrical damage, area effect */
#define TRAP_TYPE_FIRE 3        /* Fire damage, area effect */
#define TRAP_TYPE_FROST 4       /* Cold damage + paralysis */
#define TRAP_TYPE_GAS 5         /* Poison gas cloud */
#define TRAP_TYPE_HOLY 6        /* Divine damage (extra vs undead) */
#define TRAP_TYPE_NEGATIVE 7    /* Negative energy + ability drain */
#define TRAP_TYPE_SONIC 8       /* Sonic damage + stun, area effect */
#define TRAP_TYPE_SPIKE 9       /* Piercing damage */
#define TRAP_TYPE_TANGLE 10     /* Slow/entangle effect */
/* Legacy trap types from old system */
#define TRAP_TYPE_DART 11           /* Piercing dart */
#define TRAP_TYPE_PIT 12            /* Spike pit */
#define TRAP_TYPE_DISPEL 13         /* Dispel magic */
#define TRAP_TYPE_AMBUSH 14         /* Spawn hostile mobs */
#define TRAP_TYPE_BOULDER 15        /* Crushing damage */
#define TRAP_TYPE_WALL_SMASH 16     /* Wall crushing */
#define TRAP_TYPE_SPIDER_HORDE 17   /* Spider swarm + web */
#define TRAP_TYPE_GLYPH 18          /* Mental damage + feeblemind */
#define TRAP_TYPE_SKELETAL_HANDS 19 /* Undead hands */
#define NUM_TRAP_TYPES 20

/* Trap Severity Levels */
#define TRAP_SEVERITY_MINOR 0
#define TRAP_SEVERITY_AVERAGE 1
#define TRAP_SEVERITY_STRONG 2
#define TRAP_SEVERITY_DEADLY 3
#define TRAP_SEVERITY_EPIC 4
#define NUM_TRAP_SEVERITIES 5

/* Trap Save Types */
#define TRAP_SAVE_NONE 0      /* No save */
#define TRAP_SAVE_REFLEX 1    /* Reflex save */
#define TRAP_SAVE_FORTITUDE 2 /* Fortitude save */
#define TRAP_SAVE_WILL 3      /* Will save */
#define NUM_TRAP_SAVE_TYPES 4

/* Trap Flags - Stored as bitvector */
#define TRAP_FLAG_DETECTED (1 << 0)       /* Trap has been detected */
#define TRAP_FLAG_DISARMED (1 << 1)       /* Trap has been disarmed */
#define TRAP_FLAG_TRIGGERED (1 << 2)      /* Trap has been triggered */
#define TRAP_FLAG_AUTO_GENERATED (1 << 3) /* Randomly generated, won't save */
#define TRAP_FLAG_RECOVERABLE (1 << 4)    /* Can be recovered/salvaged */
#define TRAP_FLAG_AREA_EFFECT (1 << 5)    /* Affects multiple targets in area */
#define TRAP_FLAG_ONE_SHOT (1 << 6)       /* Destroyed after triggering */
#define TRAP_FLAG_MAGICAL (1 << 7)        /* Magical trap (detect magic works) */
#define TRAP_FLAG_MECHANICAL (1 << 8)     /* Mechanical trap */
#define TRAP_FLAG_ROL_EXIT (1 << 9)       /* Converted RoL persisted exit trap */
#define TRAP_FLAG_REUSABLE (1 << 10)      /* Remains armed after triggering */

/* Special Effects that traps can inflict */
#define TRAP_SPECIAL_NONE 0
#define TRAP_SPECIAL_PARALYSIS 1        /* Paralyzed for duration */
#define TRAP_SPECIAL_SLOW 2             /* Slowed movement */
#define TRAP_SPECIAL_STUN 3             /* Stunned */
#define TRAP_SPECIAL_POISON 4           /* Poisoned */
#define TRAP_SPECIAL_ABILITY_DRAIN 5    /* Ability score damage */
#define TRAP_SPECIAL_LEVEL_DRAIN 6      /* Negative level */
#define TRAP_SPECIAL_ENTANGLE 7         /* Entangled/webbed */
#define TRAP_SPECIAL_BLIND 8            /* Blinded */
#define TRAP_SPECIAL_FEEBLEMIND 9       /* Intelligence damage */
#define TRAP_SPECIAL_SUMMON_CREATURE 10 /* Summons hostile creature */
#define NUM_TRAP_SPECIAL_EFFECTS 11

/*end traps*/

#define NUM_OF_ZONE_ROOMS_PER_RANDOM_TRAP 33
#define NUM_OF_ZONE_ROOMS_PER_RANDOM_CHEST 33
#define RANDOM_TREASURE_CHEST_VNUM 837
#define RANDOM_TREASURE_TRAP_VNUM 838

/* Room flags: used in room_data.room_flags */
/* WARNING: In the world files, NEVER set the bits marked "R" ("Reserved") */
#define ROOM_DARK 0         /**< Dark room, light needed to see */
#define ROOM_DEATH 1        /**< Death trap, instant death */
#define ROOM_NOMOB 2        /**< MOBs not allowed in room */
#define ROOM_INDOORS 3      /**< Indoors, no weather */
#define ROOM_PEACEFUL 4     /**< Violence not allowed	*/
#define ROOM_SOUNDPROOF 5   /**< Shouts, gossip blocked */
#define ROOM_NOTRACK 6      /**< Track won't go through */
#define ROOM_NOMAGIC 7      /**< Magic not allowed */
#define ROOM_TUNNEL 8       /**< Room for only 1 pers	*/
#define ROOM_PRIVATE 9      /**< Can't teleport in */
#define ROOM_STAFFROOM 10   /**< LVL_STAFF+ only allowed */
#define ROOM_HOUSE 11       /**< (R) Room is a house */
#define ROOM_HOUSE_CRASH 12 /**< (R) House needs saving */
#define ROOM_ATRIUM 13      /**< (R) The door to a house */
#define ROOM_OLC 14         /**< (R) Modifyable/!compress */
#define ROOM_BFS_MARK 15    /**< (R) breath-first srch mrk */
#define ROOM_WORLDMAP 16    /**< World-map style maps here */
#define ROOM_REGEN 17       /* regen room */
#define ROOM_FLY_NEEDED 18  /* will drop without fly */
#define ROOM_NORECALL 19    /* no recalling from/to this room */
#define ROOM_SINGLEFILE 20  /* very narrow room */
#define ROOM_NOTELEPORT 21  /* no teleportin from/to this room */
#define ROOM_MAGICDARK 22   /* pitch black, not lightable */
#define ROOM_MAGICLIGHT 23  /* lit */
#define ROOM_NOSUMMON 24    /* no summoning from/to this room */
#define ROOM_NOHEAL 25      /* all regen stops in this room */
#define ROOM_NOFLY 26       /* can't fly in this room */
#define ROOM_FOG 27         /* fogged (hamper vision/stops daylight) */
#define ROOM_AIRY 28        /* airy (breathe underwater) */
#define ROOM_OCCUPIED                                                                              \
  29                            /* Used only in wilderness zones, if set the \ \ \ \
                                   room will be kept and used for the set    \ \ \ \
                                   coordinates. */
#define ROOM_SIZE_TINY 30       /* need to be tiny or smaller to enter */
#define ROOM_SIZE_DIMINUTIVE 31 /* need to be diminutive or smaller to enter */
#define ROOM_CLIMB_NEEDED 32    /* need climb skill, based on zone level */
#define ROOM_HASTRAP 33         /* has trap (attached via trap system) */
#define ROOM_GENDESC                                                                               \
  34                         /* Must be a wilderness room!  Use generated \ \ \ \
                                  descriptions in a static room, useful for  \ \ \ \
                                  rooms that block different directions.     \ \ \ \
                                  (eg. around obstacles.) */
#define ROOM_PLAYER_SHOP 35  /* indicates player shop, currently used so hsort() won't work */
#define ROOM_RANDOM_TRAP 36  // Auto-generate trap in this room on zone reset
#define ROOM_RANDOM_CHEST 37 // a random treasure chest will load in this room
#define ROOM_HARVEST_NODE 38 // this room will always load a harvest node
#define ROOM_ROAD 39
#define ROOM_VEHICLE 40        // Room that vehicles/ships can move through
#define ROOM_DOCKABLE 41       // Room where ships can dock
#define ROOM_NO_PRECIP 42      /* Suppress precipitation/weather messages */
#define ROOM_ARENA 43          /* Arena combat and death rules */
#define ROOM_ROL_JAIL 44       /* RoL justice-system compatibility marker */
#define ROOM_PSP_REGEN 45      /* Double psionic power regeneration */
#define ROOM_ROL_HOME_RESET 46 /* Update a wandering mobile's home after a successful exit */
#define ROOM_ROL_ASTRAL 47     /* Converted source room is on the Astral Plane */
/* idea:  possible room-flag for doing free memorization w/o spellbooks */
/****/
/** The total number of Room Flags */
#define NUM_ROOM_FLAGS 48

/* Room affects */
/* Old room-affection system, could be replaced by room-events
   theoritically, but for the time being its still in usage */
#define RAFF_FOG (1 << 0)
#define RAFF_DARKNESS (1 << 1)
#define RAFF_LIGHT (1 << 2)
#define RAFF_STINK (1 << 3)
#define RAFF_BILLOWING (1 << 4)
#define RAFF_ANTI_MAGIC (1 << 5)
#define RAFF_ACID_FOG (1 << 6)
#define RAFF_BLADE_BARRIER (1 << 7)
#define RAFF_SPIKE_GROWTH (1 << 8)
#define RAFF_SPIKE_STONES (1 << 9)
#define RAFF_HOLY (1 << 10)
#define RAFF_UNHOLY (1 << 11)
#define RAFF_OBSCURING_MIST (1 << 12)
#define RAFF_DIFFICULT_TERRAIN (1 << 13)
#define RAFF_SACRED_SPACE (1 << 14)
#define RAFF_KAPAK_ACID (1 << 15)
#define RAFF_AIRY_WATER (1 << 16)
#define RAFF_CAMP (1 << 17)
#define RAFF_IMPROVED_CAMP (1 << 18) /* set along with RAFF_CAMP */
/** The total number of Room Affections */
#define NUM_RAFF 19

/* Zone reset states: Used in zone_data.reset_state */
#define ZONE_RESET_NORMAL 0 /**< Zone is operating normally */
#define ZONE_RESET_ACTIVE 1 /**< Zone is currently being reset */

/* Zone info: Used in zone_data.zone_flags */
#define ZONE_CLOSED 0   /**< Zone is closed - players cannot enter */
#define ZONE_NOIMMORT 1 /**< Immortals (below LVL_GRSTAFF) cannot enter this zone */
#define ZONE_QUEST 2    /**< This zone is a quest zone (not implemented) */
#define ZONE_GRID 3     /**< Zone is 'on the grid', connected, show on 'areas' */
#define ZONE_OPEN ZONE_GRID
#define ZONE_NOBUILD 4  /**< Building is not allowed in the zone */
#define ZONE_NOASTRAL 5 /**< No teleportation magic will work to or from this zone */
#define ZONE_NOTELEPORT ZONE_NOASTRAL
#define ZONE_WORLDMAP 6     /**< Whole zone uses the WORLDMAP by default */
#define ZONE_NOCLAIM 7      /**< Zone can't be claimed, or popularity changed */
#define ZONE_ASTRAL_PLANE 8 /* astral plane */
#define ZONE_ETH_PLANE 9    /* ethereal plane */
#define ZONE_ELEMENTAL 10   /* elemental plane */
#define ZONE_WILDERNESS 11
#define ZONE_RANDOM_CHESTS 12 // random treasure chests will load in this zone
#define ZONE_RANDOM_TRAPS 13  // Auto-generate traps in this zone on reset
#define ZONE_NOMAP 14
#define ZONE_HUNTS 15             // zone can allow hunts to load within
#define ZONE_MISSIONS 16          // zone can allow missions to load within
#define ZONE_RANDOM_ENCOUNTERS 17 // zone can allow random encounters to load within
#define ZONE_ROL_RESET_COMPAT 18  // zone uses Realms of Luminari reset dependency semantics
/** The total number of Zone Flags */
#define NUM_ZONE_FLAGS 19

/* Goto Zones: Used by the goto command to quickly go to specific zones on the worldmap */
#define NUM_GOTO_ZONES 10

/* Map points refer to locations shown on the asciimap, with the purpose of
** displaying the asciimap on a web site.  Hovering over these points will
** display the name of the location */
#define NUM_MAP_POINTS 27

#define NUM_FEMALE_NAMES 110
#define NUM_MALE_NAMES 110
#define NUM_SURNAMES 210

/* Exit info: used in room_data.dir_option.exit_info */
#define EX_ISDOOR (1 << 0) /**< Exit is a door */
#define EX_CLOSED (1 << 1) /**< The door is closed */
#define EX_LOCKED (1 << 2)
#define EX_PICKPROOF (1 << 3)     /**< Lock can't be picked */
#define EX_HIDDEN (1 << 4)        /**< Exit is hidden, easy difficulty to find. */
#define EX_HIDDEN_MEDIUM (1 << 5) /**< Exit is hidden, medium difficulty to find. */
#define EX_HIDDEN_HARD (1 << 6)   /**< Exit is hidden, hard difficulty to find. */
#define EX_LOCKED_MEDIUM (1 << 7) /**< The door is locked, medium difficulty to pick. */
#define EX_LOCKED_HARD (1 << 8)   /**< The door is locked, hard difficulty to pick. */
#define EX_LOCKED_EASY (1 << 9)   /**< The door is locked, easy to pick */
#define EX_HIDDEN_EASY (1 << 10)
#define EX_BLOCKED (1 << 11) /**< Exit is blocked by a reset-controlled obstruction. */
/** The total number of Exit Bits */
#define NUM_EXIT_BITS 12

/* Sector types: used in room_data.sector_type */
#define SECT_INSIDE 0         /**< Indoors, connected to SECT macro. */
#define SECT_CITY 1           /**< In a city			*/
#define SECT_FIELD 2          /**< In a field		*/
#define SECT_FOREST 3         /**< In a forest		*/
#define SECT_HILLS 4          /**< In the hills		*/
#define SECT_MOUNTAIN 5       /**< On a mountain		*/
#define SECT_WATER_SWIM 6     /**< Swimmable water		*/
#define SECT_WATER_NOSWIM 7   /**< Water - need a boat	*/
#define SECT_FLYING 8         /**< Flying			*/
#define SECT_UNDERWATER 9     /**< Underwater		*/
#define SECT_ZONE_START 10    // zone start (for asciimap)
#define SECT_ROAD_NS 11       // road runing north-south
#define SECT_ROAD_EW 12       // road running east-north
#define SECT_ROAD_INT 13      // road intersection
#define SECT_DESERT 14        // desert
#define SECT_OCEAN 15         // ocean (ships only, unfinished)
#define SECT_MARSHLAND 16     // marsh/swamps
#define SECT_HIGH_MOUNTAIN 17 // mountains (climb only)
#define SECT_PLANES 18        // non-prime (no effect yet)
#define SECT_OUTTER_PLANES SECT_PLANES
#define SECT_UD_WILD 19   // the outdoors of the underdark
#define SECT_UD_CITY 20   // city in the underdark
#define SECT_UD_INSIDE 21 // inside in the underdark
#define SECT_UD_WATER 22  // water in the underdark
#define SECT_UD_NOSWIM 23 // water, boat needed, in the underdark
#define SECT_UD_WATER_NOSWIM SECT_UD_NOSWIM
#define SECT_UD_NOGROUND 24 // chasm in the underdark (Flying)
#define SECT_LAVA 25        // lava (damaging)
#define SECT_D_ROAD_NS 26   // dirt road
#define SECT_D_ROAD_EW 27   // dirt road
#define SECT_D_ROAD_INT 28  // dirt road
#define SECT_CAVE 29        // cave
/* The following were added with the wilderness system - Ornir */
#define SECT_JUNGLE 30 // jungle, wet, mid elevations, hot.
#define SECT_TUNDRA 31 // tundra, dry, high elevations, extreme cold.
#define SECT_TAIGA 32  // boreal forest, higher elevations, cold.
#define SECT_BEACH 33  // beach, borders low areas and water.
#define SECT_SEAPORT 34
#define SECT_INSIDE_ROOM 35
#define SECT_RIVER 36
/* End wilderness sectors. These can (and should!) be used in zones too! */
/** The total number of room Sector Types */
#define NUM_ROOM_SECTORS 37

#define TERRAIN_TYPE_NONE 0;
#define TERRAIN_TYPE_URBAN 1
#define TERRAIN_TYPE_WATER 2
#define TERRAIN_TYPE_FOREST 3
#define TERRAIN_TYPE_MOUNTAINS 4
#define TERRAIN_TYPE_DESERT 5
#define TERRAIN_TYPE_SWAMP 6
#define TERRAIN_TYPE_CAVERNS 7
#define TERRAIN_TYPE_PLAINS 8

#define NUM_TERRAIN_TYPES 9

/* char and mob-related defines */

/* History */
#define HIST_ALL 0      /**< Index to history of all channels */
#define HIST_SAY 1      /**< Index to history of all 'say' */
#define HIST_GOSSIP 2   /**< Index to history of all 'gossip' */
#define HIST_WIZNET 3   /**< Index to history of all 'wiznet' */
#define HIST_TELL 4     /**< Index to history of all 'tell' */
#define HIST_SHOUT 5    /**< Index to history of all 'shout' */
#define HIST_GRATS 6    /**< Index to history of all 'grats' */
#define HIST_HOLLER 7   /**< Index to history of all 'holler' */
#define HIST_AUCTION 8  /**< Index to history of all 'auction' */
#define HIST_CLANTALK 9 /**< Index to history of all 'clantalk' */
#define HIST_GSAY 10    /**< Index to history of all 'gsay' */
#define HIST_GTELL HIST_GSAY
#define HIST_OSAY 11 /**< Index to history of all 'osay' */
#define HIST_RSAY 12 /**< Index to history of all 'rsay' */
/**/
#define NUM_HIST 13    /**< Total number of history indexes */
#define HISTORY_SIZE 5 /**< Number of last commands kept in each history */

/* Group Defines */
#define GROUP_OPEN (1 << 0)  /**< Group is open for members */
#define GROUP_ANON (1 << 1)  /**< Group is Anonymous */
#define GROUP_NPC (1 << 2)   /**< Group created by NPC and thus not listed */
#define GROUP_LOOTZ (1 << 3) /**< Group will be using the group phat lootz system */

// size definitions, based on DnD3.5
#define SIZE_UNDEFINED (-1)
#define SIZE_RESERVED 0
#define SIZE_FINE 1
#define SIZE_DIMINUTIVE 2
#define SIZE_TINY 3
#define SIZE_SMALL 4
#define SIZE_MEDIUM 5
#define SIZE_LARGE 6
#define SIZE_HUGE 7
#define SIZE_GARGANTUAN 8
#define SIZE_COLOSSAL 9
/* ** */
#define NUM_SIZES 10

/* this sytem is built on top of stock alignment
 * which is a value between -1000 to 1000
 * alignments */
#define LAWFUL_GOOD 0
#define NEUTRAL_GOOD 1
#define CHAOTIC_GOOD 2
#define LAWFUL_NEUTRAL 3
#define TRUE_NEUTRAL 4
#define CHAOTIC_NEUTRAL 5
#define LAWFUL_EVIL 6
#define NEUTRAL_EVIL 7
#define CHAOTIC_EVIL 8
/***/
#define NUM_ALIGNMENTS 9
/***/

/* PC classes */
#define CLASS_UNDEFINED (-1) /**< PC Class undefined */
#define CLASS_WIZARD 0       /**< PC Class wizard */
#define CLASS_CLERIC 1       /**< PC Class Cleric */
#define CLASS_ROGUE 2        /**< PC Class Rogue (former Thief) */
#define CLASS_WARRIOR 3      /**< PC Class Warrior */
#define CLASS_MONK 4         /**< PC Class monk */
#define CLASS_DRUID 5        // druids
#define CLASS_BERSERKER 6    // berserker
#define CLASS_SORCERER 7
#define CLASS_PALADIN 8
#define CLASS_RANGER 9
#define CLASS_BARD 10
#define CLASS_WEAPON_MASTER 11
#define CLASS_WEAPONMASTER CLASS_WEAPON_MASTER
#define CLASS_ARCANE_ARCHER 12
#define CLASS_ARCANEARCHER CLASS_ARCANE_ARCHER
#define CLASS_STALWART_DEFENDER 13
#define CLASS_STALWARTDEFENDER CLASS_STALWART_DEFENDER
#define CLASS_SHIFTER 14
#define CLASS_DUELIST 15
#define CLASS_MYSTIC_THEURGE 16
#define CLASS_MYSTICTHEURGE CLASS_MYSTIC_THEURGE
#define CLASS_ALCHEMIST 17
#define CLASS_ARCANE_SHADOW 18
#define CLASS_SACRED_FIST 19
#define CLASS_ELDRITCH_KNIGHT 20
#define CLASS_PSIONICIST 21
#define CLASS_PSION CLASS_PSIONICIST
#define CLASS_SPELLSWORD 22
#define CLASS_SHADOW_DANCER 23
#define CLASS_SHADOWDANCER CLASS_SHADOW_DANCER
#define CLASS_BLACKGUARD 24
#define CLASS_ASSASSIN 25
#define CLASS_INQUISITOR 26
#define CLASS_SUMMONER 27
#define CLASS_WARLOCK 28
#define CLASS_NECROMANCER 29
#define CLASS_PALE_MASTER CLASS_NECROMANCER
#define CLASS_KNIGHT_OF_SOLAMNIA 30 /* Combined Crown/Sword/Rose - 20 levels */
#define CLASS_KNIGHT_OF_THE_THORN 31
#define CLASS_KNIGHT_OF_THE_SKULL 32
#define CLASS_KNIGHT_OF_THE_LILY 33
#define CLASS_DRAGONRIDER 34
#define CLASS_ARTIFICER 35
#define CLASS_PLACEHOLDER_1 36
#define CLASS_PLACEHOLDER_2 37
//#define CLASS_PSYCHIC_WARRIOR   17
//#define CLASS_PSY_WARR CLASS_PSYCHIC_WARRIOR
//#define CLASS_SOULKNIFE         18
//#define CLASS_SOUL_KNIFE CLASS_SOULKNIFE
//#define CLASS_WILDER            19
/* !!!---- CRITICAL ----!!! make sure to add class names to constants.c's
   class_names[] - we are dependent on that for loading the feat-list */
/** Total number of available PC Classes */
#define NUM_CLASSES 38

// related to pc (classes, etc)
/* note that max_classes was established to reign in some of the
   pfile arrays associated with classes */
#define MAX_CLASSES 38 // total number of maximum pc classes
#define NUM_CASTERS 9  // direct reference to pray array
/*  x wizard 1
 *  x sorcerer 2
 *  x cleric 3
 *  x druid 4
 *  x bard 5
 *  x paladin 6
 *  x ranger 7
 * ****  load_prayX has to be changed in players.c manually for this ****
 */
/**************************/

// DRAGON BOND TYPES
#define DRAGON_BOND_NONE 0
#define DRAGON_BOND_CHAMPION 1
#define DRAGON_BOND_MAGE 2
#define DRAGON_BOND_SCION DRAGON_BOND_MAGE
#define DRAGON_BOND_KIN 3
#define NUM_DRAGON_BOND_TYPES 4

/* cleric domains */
#define DOMAIN_UNDEFINED 0
#define DOMAIN_AIR 1
#define DOMAIN_EARTH 2
#define DOMAIN_FIRE 3
#define DOMAIN_WATER 4
#define DOMAIN_CHAOS 5
#define DOMAIN_DESTRUCTION 6
#define DOMAIN_EVIL 7
#define DOMAIN_GOOD 8
#define DOMAIN_HEALING 9
#define DOMAIN_KNOWLEDGE 10
#define DOMAIN_LAW 11
#define DOMAIN_TRICKERY 12
#define DOMAIN_PROTECTION 13
#define DOMAIN_TRAVEL 14
#define DOMAIN_WAR 15
/****************/
#define NUM_DOMAINS 16

// Domains not yet implemented
#define DOMAIN_ANIMAL 0
#define DOMAIN_DEATH 0
#define DOMAIN_LUCK 0
#define DOMAIN_MAGIC 0
#define DOMAIN_PLANT 0
#define DOMAIN_STRENGTH 0
#define DOMAIN_SUN 0
#define DOMAIN_UNIVERSAL 0
#define DOMAIN_ARTIFICE 0
#define DOMAIN_CHARM 0
#define DOMAIN_COMMUNITY 0
#define DOMAIN_CREATION 0
#define DOMAIN_DARKNESS 0
#define DOMAIN_GLORY 0
#define DOMAIN_LIBERATION 0
#define DOMAIN_MADNESS 0
#define DOMAIN_NOBILITY 0
#define DOMAIN_REPOSE 0
#define DOMAIN_RUNE 0
#define DOMAIN_SCALYKIND 0
#define DOMAIN_WEATHER 0
#define DOMAIN_MEDITATION 0
#define DOMAIN_FORGE 0
#define DOMAIN_PASSION 0
#define DOMAIN_INSIGHT 0
#define DOMAIN_TREACHERY 0
#define DOMAIN_STORM 0
#define DOMAIN_PESTILENCE 0
#define DOMAIN_SUFFERING 0
#define DOMAIN_RETRIBUTION 0
#define DOMAIN_PLANNING 0
#define DOMAIN_CRAFT 0
#define DOMAIN_DWARF 0
#define DOMAIN_TIME 0
#define DOMAIN_FAMILY 0
#define DOMAIN_MOON 0
#define DOMAIN_DROW 0
#define DOMAIN_ELF 0
#define DOMAIN_CAVERN 0
#define DOMAIN_ILLUSION 0
#define DOMAIN_SPELL 0
#define DOMAIN_HATRED 0
#define DOMAIN_TYRANNY 0
#define DOMAIN_FATE 0
#define DOMAIN_RENEWAL 0
#define DOMAIN_METAL 0
#define DOMAIN_OCEAN 0
#define DOMAIN_MOBILITY 0
#define DOMAIN_PORTAL 0
#define DOMAIN_TRADE 0
#define DOMAIN_UNDEATH 0
#define DOMAIN_MENTALISM 0
#define DOMAIN_GNOME 0
#define DOMAIN_HALFLING 0
#define DOMAIN_ORC 0
#define DOMAIN_SPIDER 0
#define DOMAIN_SLIME 0
#define DOMAIN_MEDIATION 0

// warding spells that need to be saved, i started using it for other stuff too since its already allocated in saving/loading functions - zusuk
#define MIRROR 0
#define STONESKIN 1
#define STORED_XP                                                                                  \
  2 /* zusuk is SO lame, he is storing lost xp here to put into corpse for ressurect :P  -zusuk */
/*---------*/
#define NUM_WARDING 3
#define MAX_WARDING                                                                                \
  10 // "warding" type spells, such as stoneskin that save (also now + etc (misc) such as saving xp lost for death)

/* at the beginning, spec_abil was an array reserved for daily resets
   considering we've converted most of our system to a cooldown system
   we have abandoned that primary purpose and converted her to an array
   of easy to use reserved values in the pfile that saves for special
   ability info we need */
#define SPELL_MANTLE 0    // spell mantle left
#define INCEND 1          // incendiary cloud
#define SONG_AFF 2        // how much to modify skill with song-affects
#define CALLCOMPANION 3   // animal companion vnum
#define CALLFAMILIAR 4    // familiars vnum
#define SORC_KNOWN 5      // true/false if can 'study'
#define RANG_KNOWN 6      // true/false if can 'study'
#define CALLMOUNT 7       // paladin mount vnum
#define WIZ_KNOWN 8       // true/false if can 'study'
#define BARD_KNOWN 9      // true/false if can 'study'
#define SHAPECHANGES 10   // druid shapechanges left today
#define C_DOOM 11         // creeping doom
#define DRUID_KNOWN 12    // true/false if can 'study'
#define AG_SPELLBATTLE 13 // arg for spellbattle racial
/* trelux weapon poison, applypoison skill */
#define TRLX_PSN_SPELL_VAL 14 // poison weapon data for trelux
#define TRLX_PSN_SPELL_LVL 15 // poison weapon data for trelux
#define TRLX_PSN_SPELL_HIT 16 // poison weapon data for trelux
#define CLOUD_K 17            /* cloud kill spells bursts remaining */
#define C_TENACIOUS_PLAGUE 18 // tenacious plague
#define CALL_ROL_TOTEM 19     /* converted RoL shaman totem choice */
#define ROL_TOTEM_USES 20     /* converted RoL shaman totem uses in current window */
#define ROL_TOTEM_WINDOW 21   /* converted RoL shaman totem window expiry, in MUD days */
/* -- */
/*---------------*/
#define NUM_SPEC_ABIL 22
#define MAX_SPEC_ABIL MAX_CLASSES
/* max = MAX_CLASSES right now, which was 30 last time i checked  */

/* max enemies, reserved space for array of ranger's favored enemies */
#define MAX_ENEMIES 10

// Memorization
/* sorc can get up to 9 + charisma bonus of stat cap 50 = 5 */
#define NUM_SLOTS 15   // conersative-value max num slots per circle
#define NUM_CIRCLES 10 // max num circles
/* how much space to reserve in the mem arrays */
#define MAX_MEM NUM_SLOTS *NUM_CIRCLES

/****************************************/
/* bard performance defines */
#define MAX_PERFORMANCE_VARS 10
#define PERFORMANCE_NONE (-1)
#define PERFORMANCE_VAR_ACTIVE 0
#define PERFORMANCE_VAR_PRIMARY 1
#define PERFORMANCE_VAR_SECONDARY 2
#define PERFORMANCE_VAR_CRESCENDO_USED 3
#define PERFORMANCE_VAR_CRESCENDO_DICE 4
#define PERFORMANCE_VAR_CRESCENDO_DC 5
#define PERFORMANCE_VAR_MAESTRA_CAST 6
#define PERFORMANCE_VAR_WARBEAT_USED 7
/* Instruments - bardic_performance */
#define INSTRUMENT_LYRE 0
#define INSTRUMENT_FLUTE 1
#define INSTRUMENT_HORN 2
#define INSTRUMENT_DRUM 3
#define INSTRUMENT_HARP 4
#define INSTRUMENT_MANDOLIN 5
/**/
#define MAX_INSTRUMENTS 6
#define INSTRUMENT_VALUE_TYPE 0
#define INSTRUMENT_VALUE_DIFFICULTY_REDUCTION 1
#define INSTRUMENT_VALUE_EFFECTIVENESS 2
#define INSTRUMENT_VALUE_BREAKABILITY 3
#define INSTRUMENT_BREAKABILITY_SCALE 11111
/****************************************/

#define INSTRUMENT_BREAKABILITY_DEFAULT 30

/* Draconic Heritages from Sorcerer Bloodline: Draconic */
#define DRACONIC_HERITAGE_NONE 0
#define DRACONIC_HERITAGE_BLACK 1
#define DRACONIC_HERITAGE_BLUE 2
#define DRACONIC_HERITAGE_GREEN 3
#define DRACONIC_HERITAGE_RED 4
#define DRACONIC_HERITAGE_WHITE 5
#define DRACONIC_HERITAGE_BRASS 6
#define DRACONIC_HERITAGE_BRONZE 7
#define DRACONIC_HERITAGE_COPPER 8
#define DRACONIC_HERITAGE_SILVER 9
#define DRACONIC_HERITAGE_GOLD 10
#define NUM_DRACONIC_HERITAGE_TYPES 11 // 1 more than the last above
#define NUM_DRAGON_TYPES NUM_DRACONIC_HERITAGE_TYPES

// Races - specific, race type defines are below
#define RACE_UNDEFINED (-1) /*Race Undefined*/
#define RACE_HUMAN 0        /* Race Human */
#define RACE_ELF 1          /* Race Elf   */
#define RACE_MOON_ELF RACE_ELF
#define RACE_DWARF 2 /* Race Dwarf */
#define RACE_SHIELD_DWARF RACE_DWARF
#define RACE_H_TROLL 3 /* Race Troll (advanced) */
#define RACE_HALF_TROLL RACE_H_TROLL
#define RACE_CRYSTAL_DWARF 4 /* crystal dwarf (epic) */
#define RACE_HALFLING 5      // halfling
#define RACE_LIGHTFOOT_HALFLING RACE_HALFLING
#define RACE_H_ELF 6 // half elf
#define RACE_HALF_ELF RACE_H_ELF
#define RACE_H_ORC 7 // half orc
#define RACE_HALF_ORC RACE_H_ORC
#define RACE_GNOME 8 // gnome
#define RACE_ROCK_GNOME RACE_GNOME
#define RACE_TRELUX 9        // trelux (epic)
#define RACE_ARCANA_GOLEM 10 // arcana golem (advanced)
#define RACE_ARCANE_GOLEM RACE_ARCANA_GOLEM
#define RACE_DROW 11 // drow
#define RACE_DROW_ELF RACE_DROW
#define RACE_DARK_ELF RACE_DROW
#define RACE_DUERGAR 12 // duergar
#define RACE_GRAY_DWARF RACE_DUERGAR
#define RACE_DARK_DWARF RACE_DUERGAR
#define RACE_DUERGAR_DWARF RACE_DUERGAR

#define RACE_HIGH_ELF 13
#define RACE_WOOD_ELF 14
#define RACE_WILD_ELF RACE_WOOD_ELF
#define RACE_HALF_DROW 15
#define RACE_DRAGONBORN 16
#define RACE_TIEFLING 17
#define RACE_STOUT_HALFLING 18
#define RACE_FOREST_GNOME 19
#define RACE_GOLD_DWARF 20
#define RACE_AASIMAR 21
#define RACE_TABAXI 22
#define RACE_GOLIATH 23
#define RACE_SHADE 24
#define RACE_FAE 25
#define RACE_GOBLIN 26
#define RACE_HOBGOBLIN 27

/* End of the original dense creation range. New playable races may be sparse. */
#define NUM_RACES 28

#define RACE_DEEP_GNOME 26
#define RACE_SVIRFNEBLIN RACE_DEEP_GNOME
#define RACE_ORC 27
#define RACE_HALF_OGRE 28
#define RACE_H_OGRE RACE_HALF_OGRE
/* Retired race IDs remain reserved for persisted character and world data. */
#define LEGACY_RACE_START 29
#define LEGACY_RACE_HUMAN 29
#define LEGACY_RACE_QUALINESTI_ELF 30
#define LEGACY_RACE_SILVANESTI_ELF 31
#define LEGACY_RACE_KAGONESTI_ELF 32
#define LEGACY_RACE_DARGONESTI_ELF 33
#define LEGACY_RACE_MOUNTAIN_DWARF 34
#define LEGACY_RACE_HILL_DWARF 35
#define LEGACY_RACE_GULLY_DWARF 36
#define LEGACY_RACE_MINOTAUR 37
#define LEGACY_RACE_KENDER 38
#define LEGACY_RACE_GNOME 39
#define LEGACY_RACE_HALF_ELF 40
#define LEGACY_RACE_BAAZ_DRACONIAN 41
#define LEGACY_RACE_GOBLIN 42
#define LEGACY_RACE_HOBGOBLIN 43


#define RACE_LICH 45    /*quest only race*/
#define RACE_VAMPIRE 46 /*quest only race*/

/* Duris descend forms, quest only */
#define RACE_DEATH_KNIGHT 55
#define RACE_WIGHT 56
#define RACE_REVENANT 57
#define RACE_SHADOW_BEAST 58
#define RACE_PHANTOM 59

#define NUM_EXTENDED_PC_RACES 47

#define LEGACY_RACE_KAPAK_DRACONIAN 48
#define LEGACY_RACE_BOZAK_DRACONIAN 49
#define LEGACY_RACE_SIVAK_DRACONIAN 50
#define LEGACY_RACE_AURAK_DRACONIAN 51
#define LEGACY_RACE_IRDA 52
#define LEGACY_RACE_OGRE 53

#define LEGACY_RACE_END 54

#define RACE_HORSE 60
#define RACE_IRON_GOLEM 61
#define RACE_DRAGON_CLOUD 62
#define RACE_DINOSAUR 63
#define RACE_PIXIE 64
#define RACE_MEDIUM_FIRE_ELEMENTAL 65
#define RACE_MEDIUM_EARTH_ELEMENTAL 66
#define RACE_MEDIUM_AIR_ELEMENTAL 67
#define RACE_MEDIUM_WATER_ELEMENTAL 68
#define RACE_FIRE_ELEMENTAL 69
#define RACE_EARTH_ELEMENTAL 70
#define RACE_AIR_ELEMENTAL 71
#define RACE_WATER_ELEMENTAL 72
#define RACE_HUGE_FIRE_ELEMENTAL 73
#define RACE_HUGE_EARTH_ELEMENTAL 74
#define RACE_HUGE_AIR_ELEMENTAL 75
#define RACE_HUGE_WATER_ELEMENTAL 76
#define RACE_APE 77
#define RACE_BOAR 78
#define RACE_CHEETAH 79
#define RACE_CROCODILE 80
#define RACE_GIANT_CROCODILE 81
#define RACE_HYENA 82
#define RACE_LEOPARD 83
#define RACE_RHINOCEROS 84
#define RACE_WOLVERINE 85
#define RACE_MEDIUM_VIPER 86
#define RACE_LARGE_VIPER 87
#define RACE_HUGE_VIPER 88
#define RACE_CONSTRICTOR_SNAKE 89
#define RACE_GIANT_CONSTRICTOR_SNAKE 90
#define RACE_TIGER 91
#define RACE_BLACK_BEAR 92
#define RACE_BROWN_BEAR 93
#define RACE_POLAR_BEAR 94
#define RACE_LION 95
#define RACE_ELEPHANT 96
#define RACE_EAGLE 97
#define RACE_GHOUL 98
#define RACE_GHAST 99
#define RACE_MUMMY 100
#define RACE_MOHRG 101
#define RACE_SMALL_FIRE_ELEMENTAL 102
#define RACE_SMALL_EARTH_ELEMENTAL 103
#define RACE_SMALL_AIR_ELEMENTAL 104
#define RACE_SMALL_WATER_ELEMENTAL 105
#define RACE_LARGE_FIRE_ELEMENTAL 106
#define RACE_LARGE_EARTH_ELEMENTAL 107
#define RACE_LARGE_AIR_ELEMENTAL 108
#define RACE_LARGE_WATER_ELEMENTAL 109
#define RACE_BLINK_DOG 110
#define RACE_OWLBEAR 111
#define RACE_SHAMBLING_MOUND 112
#define RACE_TREANT 113
#define RACE_MYCONID 114
#define RACE_MYCANOID RACE_MYCONID
#define RACE_SKELETON 115
#define RACE_ZOMBIE 116
#define RACE_WOLF 117
#define RACE_GREAT_CAT 118
#define RACE_MANDRAGORA 119
#define RACE_AEON_THELETOS 120
#define RACE_STIRGE 121
#define RACE_WHITE_DRAGON 122
#define RACE_BLACK_DRAGON 123
#define RACE_GREEN_DRAGON 124
#define RACE_BLUE_DRAGON 125
#define RACE_RED_DRAGON 126
#define RACE_MANTICORE 127
#define RACE_EFREETI 128
#define RACE_RAT 129
#define RACE_BAT 130
#define RACE_GARGANTUAN_FIRE_ELEMENTAL 131
#define RACE_GARGANTUAN_EARTH_ELEMENTAL 132
#define RACE_GARGANTUAN_AIR_ELEMENTAL 133
#define RACE_GARGANTUAN_WATER_ELEMENTAL 134
#define RACE_COLOSSAL_FIRE_ELEMENTAL 135
#define RACE_COLOSSAL_EARTH_ELEMENTAL 136
#define RACE_COLOSSAL_AIR_ELEMENTAL 137
#define RACE_COLOSSAL_WATER_ELEMENTAL 138
#define RACE_DIRE_ELEPHANT 139
#define RACE_DIRE_CONSTRICTOR_SNAKE 140
#define RACE_DIRE_VIPER 141
#define RACE_DIRE_CROCODILE 142
#define RACE_GREATER_TREANT 143
#define RACE_ELDER_TREANT 144
#define RACE_ROC 145
#define RACE_DIRE_ROC 146
#define RACE_PURPLE_WORM 147
#define RACE_CRIMSON_WORM 148
#define RACE_WEMIC 149
#define RACE_HALF_ILLITHID 150
#define RACE_ILLITHID RACE_HALF_ILLITHID
#define RACE_YUAN_TI 151
#define RACE_YUANTI RACE_YUAN_TI
/* Duris races */
#define RACE_CENTAUR 152
#define RACE_GITHZERAI 153
#define RACE_FIRBOLG 154
#define RACE_GITHYANKI 155
#define RACE_KOBOLD 156
#define RACE_DRIDER 157
#define RACE_THRI_KREEN 158
#define RACE_MINOTAUR 159
#define RACE_KUO_TOA 160
#define RACE_OROG 161
#define RACE_HARPY 162
#define RACE_STORMKIN 163
/**/
/* Number of creation-selectable races, independent of their numeric IDs. */
#define NUM_CREATION_RACES 45
/* Array bound for every concrete PC, NPC, and form race. */
#define NUM_EXTENDED_RACES 164
/*****/

// npc sub-race types, currently our NPC's get 3 of these
#define SUBRACE_UNDEFINED (-1) /*Race Undefined*/
#define SUBRACE_UNKNOWN 0
#define SUBRACE_AIR 1
#define SUBRACE_ANGEL 2
#define SUBRACE_AQUATIC 3
#define SUBRACE_ARCHON 4
#define SUBRACE_AUGMENTED 5
#define SUBRACE_CHAOTIC 6
#define SUBRACE_COLD 7
#define SUBRACE_EARTH 8
#define SUBRACE_EVIL 9
#define SUBRACE_EXTRAPLANAR 10
#define SUBRACE_FIRE 11
#define SUBRACE_GOBLINOID 12
#define SUBRACE_GOOD 13
#define SUBRACE_INCORPOREAL 14
#define SUBRACE_LAWFUL 15
#define SUBRACE_NATIVE 16
#define SUBRACE_REPTILIAN 17
#define SUBRACE_SHAPECHANGER 18
#define SUBRACE_SWARM 19
#define SUBRACE_WATER 20
#define SUBRACE_DARKLING 21
#define SUBRACE_VAMPIRE 22
// total
#define NUM_SUB_RACES 23
/* how many subrace-types can a mobile have? */
/* note, if this is changed, a lot of other places have
 * to be changed as well -zusuk */
#define MAX_SUBRACES 3

// pc sub-race types, so far used for animal shapes spell
#define PC_SUBRACE_UNDEFINED (-1) /*Race Undefined*/
#define PC_SUBRACE_UNKNOWN 0
#define PC_SUBRACE_BADGER 1
#define PC_SUBRACE_PANTHER 2
#define PC_SUBRACE_BEAR 3
#define PC_SUBRACE_G_CROCODILE 4
// total
#define MAX_PC_SUBRACES 5

/* here we have our race types, like family category of races
   used for both pc and npc's currently */
#define RACE_TYPE_UNDEFINED (-1)
#define RACE_TYPE_UNKNOWN 0
#define RACE_TYPE_HUMANOID 1
#define RACE_TYPE_UNDEAD 2
#define RACE_TYPE_ANIMAL 3
#define RACE_TYPE_DRAGON 4
#define RACE_TYPE_GIANT 5
#define RACE_TYPE_ABERRATION 6
#define RACE_TYPE_CONSTRUCT 7
#define RACE_TYPE_ELEMENTAL 8
#define RACE_TYPE_FEY 9
#define RACE_TYPE_MAGICAL_BEAST 10
#define RACE_TYPE_MONSTROUS_HUMANOID 11
#define RACE_TYPE_OOZE 12
#define RACE_TYPE_OUTSIDER 13
#define RACE_TYPE_PLANT 14
#define RACE_TYPE_VERMIN 15
#define RACE_TYPE_LYCANTHROPE 16
/**/
#define NUM_RACE_TYPES 17
/**/

/* Sex */
#define SEX_NEUTRAL 0 /**< Neutral Sex (Hermaphrodite) */
#define SEX_MALE 1    /**< Male Sex (XY Chromosome) */
#define SEX_FEMALE 2  /**< Female Sex (XX Chromosome) */
/** Total number of Genders */
#define NUM_GENDERS 3
#define NUM_SEX NUM_GENDERS


#define REGION_NONE 0
#define REGION_ASHENPORT 1
#define REGION_SANCTUS 2
#define REGION_ONDUIS 3
#define REGION_SELERISH 4
#define REGION_CARSTAN 5
#define REGION_AXTROS 6
#define REGION_HIR 7
#define REGION_QUECHIAN 8
#define REGION_VAILAND 9
#define REGION_OORPII 10
#define REGION_KELLUST 11
#define REGION_EAST_UBDINA 12
#define REGION_WEST_UBDINA 13
#define NUM_REGIONS 14


/* factions */
#define FACTION_NONE 0
#define FACTION_ADVENTURER 0
#define FACTION_ADVENTURERS 0
#define FACTION_FREELANCE 0
#define FACTION_FREELANCERS 0
#define FACTION_THE_ORDER 1
#define FACTION_ORDER 1
#define FACTION_DARKLINGS 2
#define FACTION_DARKLING 2
#define FACTION_CRIMINAL 3
#define NUM_FACTIONS 4

// cities

#define CITY_NONE 0
#define CITY_ASHENPORT 1
#define CITY_SANCTUS 2

#define NUM_CITIES 3


/* Positions */
#define POS_DEAD 0      /**< Position = dead */
#define POS_MORTALLYW 1 /**< Position = mortally wounded */
#define POS_INCAP 2     /**< Position = incapacitated */
#define POS_STUNNED 3   /**< Position = stunned	*/
#define POS_SLEEPING 4  /**< Position = sleeping */
#define POS_RECLINING 5 /**< Position = reclining */
#define POS_CRAWLING 5  /**< Position = crawling - at behest of ornir */
#define POS_RESTING 6   /**< Position = resting	*/
#define POS_SITTING 7   /**< Position = sitting	*/
#define POS_FIGHTING 8  /**< Position = fighting */
#define POS_STANDING 9  /**< Position = standing */
/** Total number of positions. */
#define NUM_POSITIONS 10

/* Player flags: used by char_data.char_specials.act */
#define PLR_KILLER 0      /**< Player is a player-killer */
#define PLR_THIEF 1       /**< Player is a player-thief */
#define PLR_FROZEN 2      /**< Player is frozen */
#define PLR_DONTSET 3     /**< Don't EVER set (ISNPC bit, set by mud) */
#define PLR_WRITING 4     /**< Player writing (board/mail/olc) */
#define PLR_MAILING 5     /**< Player is writing mail */
#define PLR_CRASH 6       /**< Player needs to be crash-saved */
#define PLR_SITEOK 7      /**< Player has been site-cleared */
#define PLR_NOSHOUT 8     /**< Player not allowed to shout/goss */
#define PLR_NOTITLE 9     /**< Player not allowed to set title */
#define PLR_DELETED 10    /**< Player deleted - space reusable */
#define PLR_LOADROOM 11   /**< Player uses nonstandard loadroom */
#define PLR_NOWIZLIST 12  /**< Player shouldn't be on wizlist */
#define PLR_NODELETE 13   /**< Player shouldn't be deleted */
#define PLR_INVSTART 14   /**< Player should enter game wizinvis */
#define PLR_CRYO 15       /**< Player is cryo-saved (purge prog) */
#define PLR_NOTDEADYET 16 /**< (R) Player being extracted */
#define PLR_BUG 17        /**< Player is writing a bug */
#define PLR_IDEA 18       /**< Player is writing an idea */
#define PLR_TYPO 19       /**< Player is writing a typo */
#define PLR_SALVATION 20  /* for salvation cleric spell */
/***************/
#define NUM_PLR_BITS 21

/* Mobile flags: used by char_data.char_specials.act */
#define MOB_SPEC 0          /**< Mob has a callable spec-proc */
#define MOB_SENTINEL 1      /**< Mob should not move */
#define MOB_SCAVENGER 2     /**< Mob picks up stuff on the ground */
#define MOB_ISNPC 3         /**< (R) Automatically set on all Mobs */
#define MOB_AWARE 4         /**< Mob can't be backstabbed */
#define MOB_AGGRESSIVE 5    /**< Mob auto-attacks everybody nearby */
#define MOB_STAY_ZONE 6     /**< Mob shouldn't wander out of zone */
#define MOB_WIMPY 7         /**< Mob flees if severely injured */
#define MOB_AGGR_EVIL 8     /**< Auto-attack any evil PC's */
#define MOB_AGGR_GOOD 9     /**< Auto-attack any good PC's */
#define MOB_AGGR_NEUTRAL 10 /**< Auto-attack any neutral PC's */
#define MOB_MEMORY 11       /**< remember attackers if attacked */
#define MOB_HELPER 12       /**< attack PCs fighting other NPCs */
#define MOB_NOCHARM 13      /**< Mob can't be charmed */
#define MOB_NOSUMMON 14     /**< Mob can't be summoned */
#define MOB_NOSLEEP 15      /**< Mob can't be slept */
#define MOB_NOBASH 16       /**< Mob can't be bashed (e.g. trees) */
#define MOB_NOBLIND 17      /**< Mob can't be blinded */
#define MOB_NOKILL 18       /**< Mob can't be attacked */
#define MOB_SENTIENT 19
#define MOB_NOTDEADYET 20 /**< (R) Mob being extracted */
#define MOB_MOUNTABLE 21
#define MOB_NODEAF 22
#define MOB_NOFIGHT 23
#define MOB_NOCLASS 24
#define MOB_NOGRAPPLE 25
#define MOB_C_ANIMAL 26
#define MOB_C_FAMILIAR 27
#define MOB_C_MOUNT 28
#define MOB_ELEMENTAL 29
#define MOB_ANIMATED_DEAD 30
#define MOB_GUARD 31       /* will protect citizen */
#define MOB_CITIZEN 32     /* will be protected by guard */
#define MOB_HUNTER 33      /* will track down foes & memory targets */
#define MOB_LISTEN 34      /* will enter room if hearing fighting */
#define MOB_LIT 35         /* light up mob */
#define MOB_PLANAR_ALLY 36 /* Controlled planar ally. */
#define MOB_NOSTEAL 37     /* Can't steal from mob*/
#define MOB_INFO_KILL 38   /* mob, when killed, sends a message in game to everyone */
/* we added a bunch of filler flags due to incompatible zone files */
#define MOB_CUSTOM_GOLD 39
#define MOB_NO_AI 40
#define MOB_MERCENARY 41 // for buying mercenary charmies, only one per person
#define MOB_ENCOUNTER 42 // this mob is used in a wilderness based random encounter
#define MOB_SHADOW 43    // call shadow for shadowdancers
#define MOB_IS_OBJ 44    // when using a mob to represent an object: ie a quest board
#define MOB_BLOCK_N 45
#define MOB_BLOCK_E 46
#define MOB_BLOCK_S 47
#define MOB_BLOCK_W 48
#define MOB_BLOCK_NE 49
#define MOB_BLOCK_SE 50
#define MOB_BLOCK_SW 51
#define MOB_BLOCK_NW 52
#define MOB_BLOCK_U 53
#define MOB_BLOCK_D 54
#define MOB_BLOCK_CLASS 55
#define MOB_BLOCK_RACE 56
#define MOB_BLOCK_LEVEL 57
#define MOB_BLOCK_ALIGN 58
#define MOB_BLOCK_ETHOS 59
#define MOB_INFO_KILL_PLR 60 /* player, when killed by mob, sends a message in game to everyone */
#define MOB_MOB_ASSIST 61    /**< Mob will assist other mobs in group/following */
#define MOB_NOCONFUSE 62
#define MOB_HUNTS_TARGET 63
#define MOB_ABIL_GRAPPLE 64
#define MOB_ABIL_PETRIFY 65
#define MOB_ABIL_TAIL_SPIKES 66
#define MOB_ABIL_LEVEL_DRAIN 67
#define MOB_ABIL_CHARM 68
#define MOB_ABIL_BLINK 69
#define MOB_ABIL_ENGULF 70
#define MOB_ABIL_CAUSE_FEAR 71
#define MOB_ABIL_CORRUPTION 72
#define MOB_ABIL_SWALLOW 73
#define MOB_ABIL_FLIGHT 74
#define MOB_ABIL_POISON 75
#define MOB_ABIL_REGENERATION 76
#define MOB_ABIL_PARALYZE 77
#define MOB_ABIL_FIRE_BREATH 78
#define MOB_ABIL_LIGHTNING_BREATH 79
#define MOB_ABIL_POISON_BREATH 80
#define MOB_ABIL_ACID_BREATH 81
#define MOB_ABIL_FROST_BREATH 82
#define MOB_ABIL_MAGIC_IMMUNITY 83
#define MOB_ABIL_INVISIBILITY 84
#define MOB_C_O_T_N 85
#define MOB_VAMP_SPWN 86
#define MOB_DRAGON_KNIGHT 87
#define MOB_MUMMY_DUST 88
#define MOB_EIDOLON 89
#define MOB_BLOCK_EVIL 90
#define MOB_BLOCK_NEUTRAL 91
#define MOB_BLOCK_GOOD 92
#define MOB_GENIEKIND 93
#define MOB_C_DRAGON 94
#define MOB_RETAINER 95
#define MOB_BUFF_OUTSIDE_COMBAT 96 /**< UNUSED - kept for backward compatibility */
#define MOB_NOPARALYZE 97
#define MOB_AI_ENABLED 98             /**< Mob uses AI for responses */
#define MOB_QUARTERMASTER 99          /**< Mob can accept/complete supply orders */
#define MOB_UNLIMITED_SPELL_SLOTS 100 /**< Mob has unlimited spell slots (bypasses slot system) */
#define MOB_CUSTOM_MOB_STATS 101 /**< Mob uses custom stat modifiers instead of category defaults */
#define MOB_NO_BLOCK_BYPASS                                                                        \
  102                 /**< Prevents Ghost perk and similar abilities from bypassing mob blocking */
#define MOB_GOLEM 103 /**< Mob is a constructed golem (for follower tracking) */
#define MOB_NOTELEPORT 104             /**< Mob cannot be teleported */
#define MOB_ROL_NICE_THIEF 105         /**< RoL: caught theft does not provoke retaliation */
#define MOB_ROL_STAY_SECTOR 106        /**< RoL: random movement remains in the same sector */
#define MOB_ROL_DELAY_HUNTER 107       /**< RoL: become a hunter after taking material damage */
#define MOB_ROL_ARCHER 108             /**< RoL: fire a ranged weapon into an adjacent room */
#define MOB_ROL_HAS_PS 109             /**< RoL: psionic mobile behavior role */
#define MOB_ROL_HAS_CL 110             /**< RoL: divine-caster mobile behavior role */
#define MOB_ROL_HAS_MU 111             /**< RoL: arcane-caster mobile behavior role */
#define MOB_ROL_HAS_TH 112             /**< RoL: rogue mobile behavior role */
#define MOB_ROL_HAS_WA 113             /**< RoL: warrior mobile behavior role */
#define MOB_ROL_AGGR_RACE_EVIL 114     /**< RoL: aggressive toward evil source races */
#define MOB_ROL_AGGR_RACE_GOOD 115     /**< RoL: aggressive toward good source races */
#define MOB_ROL_DEMON 116              /**< RoL: implicit standard demon behavior */
#define MOB_ROL_DEVIL 117              /**< RoL: implicit standard devil behavior */
#define MOB_ROL_UMBERHULK 118          /**< RoL: implicit standard umber-hulk behavior */
#define MOB_ROL_FADE_FAMILIAR 119      /**< RoL: familiar fades without a corpse */
#define MOB_ROL_FADE_MOUNT 120         /**< RoL: conjured mount fades without a corpse */
#define MOB_ROL_FADE_MONSTER 121       /**< RoL: conjured monster fades without a corpse */
#define MOB_ROL_ANGEL 122              /**< RoL: preserves source angel identity */
#define MOB_ROL_TOTEM_SPIRIT 123       /**< RoL: shaman totem spirit fades without a corpse */
#define MOB_ROL_BLACK_VAPOR_DEATH 124  /**< RoL: undead uses Bloodstone's death message */
#define MOB_ROL_ABYSS_FORGED 125       /**< RoL: wielded abyss-forged weapons dissolve on death */
#define MOB_ROL_BEHOLDER 126           /**< RoL: preserves source beholder identity */
#define MOB_ROL_LYCANTHROPE_SUMMON 127 /**< RoL: call lycanthrope summon prototype */
/**********************/
#define NUM_MOB_FLAGS 128
/**********************/
/**********************/

#define EIDOLON_BASE_FORM_NONE 0
#define EIDOLON_BASE_FORM_AVIAN 1
#define EIDOLON_BASE_FORM_BIPED 2
#define EIDOLON_BASE_FORM_QUADRUPED 3
#define EIDOLON_BASE_FORM_SERPENTINE 4
#define EIDOLON_BASE_FORM_TAURIC 5

#define NUM_EIDOLON_BASE_FORMS 6


/* Defines for Mag_Summons */
// objects
#define OBJ_CLONE 161 /**< vnum for clone material. */
// mobiles
#define MOB_CLONE 10          /**< vnum for the clone mob. */
#define MOB_ZOMBIE 11         /* animate dead levels 1-7 */
#define MOB_GHOUL 35          // " " level 11+
#define MOB_GIANT_SKELETON 36 // " " level 21+
#define MOB_MUMMY 37          // " " level 30
#define MOB_MUMMY_LORD 38     // epic spell mummy dust
#define MOB_RED_DRAGON 39     // epic spell dragon knight
#define MOB_SHELGARNS_BLADE 40
#define MOB_DIRE_BADGER 41 // summon creature i
#define MOB_DIRE_BOAR 42   // " " ii
#define MOB_DIRE_WOLF 43   // " " iii
#define MOB_PHANTOM_STEED 44
// 45    wizard eye
#define MOB_DIRE_SPIDER 46 // summon creature iv
// 47    wall of force
#define MOB_DIRE_BEAR 48 // summon creature v
#define MOB_HOUND 49
#define MOB_DIRE_TIGER 50 // summon creature vi
#define MOB_FIRE_ELEMENTAL 51
#define MOB_EARTH_ELEMENTAL 52
#define MOB_AIR_ELEMENTAL 53
#define MOB_WATER_ELEMENTAL 54      // these elementals are for rest of s.c.
#define MOB_GHOST 55                // great animation
#define MOB_SPECTRE 56              // great animation
#define MOB_BANSHEE 57              // great animation
#define MOB_WIGHT 58                // great animation
#define MOB_BLADE_OF_DISASTER 59    // black blade of disaster
#define MOB_ECTOPLASMIC_SHAMBLER 93 // ectoplasmic shambler psionic ability


#define MOB_DIRE_RAT 9400 // summon natures ally i
#define MOB_MOUNT_SPELL 101320
#define MOB_CHILDREN_OF_THE_NIGHT_WOLVES                                                           \
  9419 // Potential mob for children of the night vampire ability.
#define MOB_CHILDREN_OF_THE_NIGHT_RATS                                                             \
  9420 // Potential mob for children of the night vampire ability.
#define MOB_CHILDREN_OF_THE_NIGHT_BATS                                                             \
  9421                                // Potential mob for children of the night vampire ability.
#define MOB_CREATE_VAMPIRE_SPAWN 9422 // Mob to use for create vampire spawn
#define MOB_GHOST_WOLF 801            // Mob to use for ghost wolf spell
#define MOB_DJINNI_KIND 101321
#define MOB_EFREETI_KIND 101322
#define MOB_MARID_KIND 101323
#define MOB_SHAITAN_KIND 101324
#define MOB_NUM_EIDOLON 802


#define OBJ_VNUM_KAPAK_POISON 20872

/**********************/
/* misc defines */
#define SHAPE_AFFECTS 3
#define MOB_ZOMBIE 11         /* animate dead levels 1-7 */
#define MOB_GHOUL 35          // " " level 11+
#define MOB_GIANT_SKELETON 36 // " " level 21+
#define MOB_MUMMY 37          // " " level 30
#define BARD_AFFECTS 8
#define MOB_PALADIN_MOUNT 70
#define MOB_PALADIN_MOUNT_SMALL 91
#define MOB_EPIC_PALADIN_MOUNT 79
#define MOB_EPIC_PALADIN_MOUNT_SMALL 92
#define MOB_EPIC_BLACKGUARD_MOUNT 1238
#define MOB_BLACKGUARD_MOUNT 1234
#define MOB_ADV_BLACKGUARD_MOUNT 1236
#define MAX_MERCS 3
/***  end misc defines ****/
/**********************/

/**********************/
/* Preference flags: used by char_data.player_specials.pref */
#define PRF_BRIEF 0        /**< Room descs won't normally be shown */
#define PRF_COMPACT 1      /**< No extra CRLF pair before prompts */
#define PRF_NOSHOUT 2      /**< Can't hear shouts */
#define PRF_NOTELL 3       /**< Can't receive tells */
#define PRF_DISPHP 4       /**< Display hit points in prompt */
#define PRF_DISPPSP 5      /**< Display psp points in prompt */
#define PRF_DISPMOVE 6     /**< Display move points in prompt */
#define PRF_AUTOEXIT 7     /**< Display exits in a room */
#define PRF_NOHASSLE 8     /**< Aggr mobs won't attack */
#define PRF_QUEST 9        /**< On quest */
#define PRF_SUMMONABLE 10  /**< Can be summoned */
#define PRF_NOREPEAT 11    /**< No repetition of comm commands */
#define PRF_HOLYLIGHT 12   /**< Can see in dark */
#define PRF_COLOR_1 13     /**< Color (low bit) */
#define PRF_COLOR_2 14     /**< Color (high bit) */
#define PRF_NOWIZ 15       /**< Can't hear wizline */
#define PRF_LOG1 16        /**< On-line System Log (low bit) */
#define PRF_LOG2 17        /**< On-line System Log (high bit) */
#define PRF_NOAUCT 18      /**< Can't hear auction channel */
#define PRF_NOGOSS 19      /**< Can't hear gossip channel */
#define PRF_NOGRATZ 20     /**< Can't hear grats channel */
#define PRF_SHOWVNUMS 21   /**< Can see VNUMs */
#define PRF_DISPAUTO 22    /**< Show prompt HP, MP, MV when < 25% */
#define PRF_CLS 23         /**< Clear screen in OLC */
#define PRF_BUILDWALK 24   /**< Build new rooms while walking */
#define PRF_AFK 25         /**< AFK flag */
#define PRF_AUTOLOOT 26    /**< Loot everything from a corpse */
#define PRF_AUTOGOLD 27    /**< Loot gold from a corpse */
#define PRF_AUTOSPLIT 28   /**< Split gold with group */
#define PRF_AUTOSAC 29     /**< Sacrifice a corpse */
#define PRF_AUTOASSIST 30  /**< Auto-assist toggle */
#define PRF_AUTOMAP 31     /**< Show map at the side of room descs */
#define PRF_AUTOKEY 32     /**< Automatically unlock locked doors when opening */
#define PRF_AUTODOOR 33    /**< Use the next available door */
#define PRF_NOCLANTALK 34  /**< Don't show ALL clantalk channels (Imm-only) */
#define PRF_AUTOSCAN 35    // automatically scan each step?
#define PRF_DISPEXP 36     // autoprompt xp display
#define PRF_DISPEXITS 37   // autoprompt exits display
#define PRF_DISPROOM 38    // display room name and/or #
#define PRF_DISPMEMTIME 39 // display memtimes
#define PRF_DISPACTIONS 40 /**< action system display on prompt */
#define PRF_AUTORELOAD 41  /**< Attempt to automatically reload weapon (xbow/slings) */
#define PRF_COMBATROLL 42  /**< extra info during combat */
#define PRF_GUI_MODE 43    /**< add special tags to code for MSDP GUI */
#define PRF_NOHINT 44      /**< show in-game hints to newer players */
#define PRF_AUTOCOLLECT 45 /**< collect ammo after combat automatically */
#define PRF_RP 46          /**< Interested in Role-Playing! */
#define PRF_AOE_BOMBS 47   /** Bombs will use splash damage instead of single target */
#define PRF_FRIGHTENED 48  /* If set, victims of fear affects will flee */
#define PRF_PVP 49     /* If set, will allow player vs. player combat against others also flagged */
#define PRF_AUTOCON 50 /* autoconsider, shows level difference of mobs in look command */
#define PRF_SMASH_DEFENSE 51     // stalwart defender level 10 ability
#define PRF_DISPGOLD 52          // will show gold in prompt
#define PRF_NO_CHARMIE_RESCUE 53 // charmie mobs won't rescue you
#define PRF_SEEK_ENCOUNTERS 54   // will try to find random encounters in wilderness
#define PRF_AVOID_ENCOUNTERS 55  // will try to avoid random encounters in wilderness
#define PRF_USE_STORED_CONSUMABLES                                                                 \
  56 // will use the stored consumables system instead of stock TBAMUD use command
#define PRF_DISPTIME 57    // shows game time in prompt
#define PRF_AUTO_STAND 58  // attempt to auto stand
#define PRF_BLOOD_DRAIN 59 // Vampires will drain blood when grappling if this is turned on.
#define PRF_AUTOHIT                                                                                \
  60 // You will hit the first eligible mob in the room when typing 'hit' by itself.
#define PRF_NO_FOLLOW 61   /**< Toggle PC followers */
#define PRF_CONDENSED 62   /**< Toggle combat condensed mode */
#define PRF_CAREFUL_PET 63 /**< Code Toggle to reduce chance of hitting pets/pets hitting you */
#define PRF_NO_RAGE 64     // Will reject casting of rage spell on them.
#define PRF_LIFE_BOND 65   // Summoner's life bond ability/feat
#define PRF_CHARMIE_COMBATROLL                                                                     \
  66 // Will display combat roll info for any of your charmies in battle.
#define PRF_AUTO_PREP 67
#define PRF_AUGMENT_BUFFS 68 // Will attempt to use max psp to augment buffs
#define PRF_AUTO_SORT 69     // will automatically sort items into the proper bag upon acquisition
#define PRF_AUTO_STORE 70    // will automatically store consumables upon acquisition
#define PRF_AUTO_GROUP 71
#define PRF_CONTAIN_AOE 72
#define PRF_NON_ROLEPLAYER 73
#define PRF_POST_COMBAT_BRIEF 74
#define PRF_AUTOBLAST 75
#define PRF_NO_CRAFT_PROGRESS 76
#define PRF_SCORE_CLASSIC 77      /**< Use classic score display instead of enhanced */
#define PRF_SCORE_COMPACT 78      /**< Use compact score layout */
#define PRF_SCORE_WIDE 79         /**< Use wide score layout (120+ chars) */
#define PRF_SCORE_NOCOLOR 80      /**< Disable colors in score display */
#define PRF_SCORE_BORDERS 81      /**< Display class-themed borders in score */
#define PRF_SCORE_RACE_SYMBOLS 82 /**< Display race symbols in score */
#define PRF_BOARDCHECK 83         /**< Display board check on login */
#define PRF_AUTOSEARCH                                                                             \
  84 /**< Automatically search for traps when moving (1/2 perception, 1/2 speed, lose initiative) */
#define PRF_SWEEPING_STRIKE 85 /**< Monk sweeping strike: auto-trip on first flurry attack */
#define PRF_VERBOSE 86         /**< Show expanded information in staff listings */

#define PRF_SCREEN_READER 87 /**< Suppress automatic maps and gameplay prompts */
#define PRF_SOUND 88         /**< Player consent to optional sound playback */

/** Total number of available PRF flags */
#define PRF_AUTORAISE 89 /**< Opt in to raising eligible direct kills. */
#define NUM_PRF_FLAGS 90

/* Score Color Theme constants */
#define SCORE_THEME_ENHANCED 0     /**< Enhanced theme with rich colors */
#define SCORE_THEME_CLASSIC 1      /**< Classic minimal coloring theme */
#define SCORE_THEME_MINIMAL 2      /**< Minimal color theme */
#define SCORE_THEME_HIGHCONTRAST 3 /**< High contrast theme for visibility */
#define SCORE_THEME_DARK 4         /**< Dark theme with muted colors */
#define SCORE_THEME_COLORBLIND 5   /**< Colorblind-friendly theme */

/* Score Display Context constants */
#define CONTEXT_NORMAL 0   /**< Normal gameplay context */
#define CONTEXT_COMBAT 1   /**< Character is in combat */
#define CONTEXT_ROLEPLAY 2 /**< Character is in roleplay mode */

/* Score Layout Template constants */
#define LAYOUT_DEFAULT 0  /**< Default layout ordering */
#define LAYOUT_COMBAT 1   /**< Combat-focused layout */
#define LAYOUT_ROLEPLAY 2 /**< Roleplay-focused layout */
#define LAYOUT_EXPLORER 3 /**< Exploration-focused layout */
#define LAYOUT_CASTER 4   /**< Magic-user focused layout */

/* Score Section constants for ordering */
#define SECTION_IDENTITY 0   /**< Character identity section */
#define SECTION_VITALS 1     /**< HP/Move/PSP section */
#define SECTION_EXPERIENCE 2 /**< Level and experience section */
#define SECTION_ABILITIES 3  /**< Stats and saves section */
#define SECTION_COMBAT 4     /**< Combat stats section */
#define SECTION_MAGIC 5      /**< Magic/PSP section */
#define SECTION_WEALTH 6     /**< Gold and wealth section */
#define SECTION_EQUIPMENT 7  /**< Equipment summary section */
#define CONTEXT_EXPLORING 3  /**< Character is exploring/moving */
#define CONTEXT_SHOPPING 4   /**< Character is shopping */
#define CONTEXT_CRAFTING 5   /**< Character is crafting */

/* Affect bits: used in char_data.char_specials.saved.affected_by */
/* WARNING: In the world files, NEVER set the bits marked "R" ("Reserved") */
#define AFF_DONTUSE 0              /**< DON'T USE! */
#define AFF_BLIND 1                /**< (R) Char is blind */
#define AFF_INVISIBLE 2            /**< Char is invisible */
#define AFF_DETECT_ALIGN 3         /**< Char is sensitive to align */
#define AFF_DETECT_INVIS 4         /**< Char can see invis chars */
#define AFF_DETECT_MAGIC 5         /**< Char is sensitive to magic */
#define AFF_SENSE_LIFE 6           /**< Char can sense hidden life */
#define AFF_WATERWALK 7            /**< Char can walk on water */
#define AFF_SANCTUARY 8            /**< Char protected by sanct */
#define AFF_GROUP 9                /**< (R) Char is grouped */
#define AFF_CURSE 10               /**< Char is cursed */
#define AFF_INFRAVISION 11         /**< Char can kinda see in dark */
#define AFF_POISON 12              /**< (R) Char is poisoned */
#define AFF_PROTECT_EVIL 13        /**< Char protected from evil */
#define AFF_PROTECT_GOOD 14        /**< Char protected from good */
#define AFF_SLEEP 15               /**< (R) Char magically asleep */
#define AFF_NOTRACK 16             /**< Char can't be tracked */
#define AFF_FLYING 17              /**< Char is flying */
#define AFF_SCUBA 18               // waterbreathe
#define AFF_WATER_BREATH AFF_SCUBA // just the more conventional name
#define AFF_SNEAK 19               /**< Char can move quietly */
#define AFF_HIDE 20                /**< Char is hidden */
#define AFF_VAMPIRIC_CURSE 21      // hit victim heals attacker
#define AFF_CHARM 22               /**< Char is charmed */
#define AFF_BLUR 23                // char has blurry image
#define AFF_POWER_ATTACK 24        // power attack mode
#define AFF_EXPERTISE 25           // combat expertise mode
#define AFF_HASTE 26               // hasted
#define AFF_TOTAL_DEFENSE 27       // total defense mode
#define AFF_ELEMENT_PROT 28        // endure elements, etc
#define AFF_DEAF 29                // deafened
#define AFF_FEAR 30                // under affect of fear
#define AFF_STUN 31                // stunned
#define AFF_PARALYZED 32           // paralyzed
#define AFF_ULTRAVISION 33         /**< Char can see in dark */
#define AFF_GRAPPLED 34            // grappled (combat maneuver)
#define AFF_TAMED 35               // tamed therefore mountable
#define AFF_CLIMB 36               // affect that allows you to climb
#define AFF_NAUSEATED 37           // nauseated - physical abilities reduced
#define AFF_NON_DETECTION 38       /* can't be scryed */
#define AFF_SLOW 39                /* supernaturally slowed - less attacks */
#define AFF_FSHIELD 40             // fire shield - reflect damage
#define AFF_CSHIELD 41             // cold shield - reflect damage
#define AFF_MINOR_GLOBE 42         // invulnerable to lower level spells
#define AFF_ASHIELD 43             // acid shield - reflect damage
#define AFF_SIZECHANGED 44         /* size is unusual, bigger or smaller class */
#define AFF_TRUE_SIGHT 45          /* highest level of enhanced magical vision */
#define AFF_SPOT 46                /* spot mode - better chance at seeing 'hide' */
#define AFF_FATIGUED 47            /* exhausted, less physically effective */
#define AFF_REGEN 48               /* regenerating health at accelerated rate */
#define AFF_DISEASE 49             /* affected by a disease */
#define AFF_TFORM 50               // tenser's transformation - powerful physical transofmration
#define AFF_GLOBE_OF_INVULN 51     /* invulernability to certain spells */
#define AFF_LISTEN 52              /* in listen mode - better chance at hearing 'sneak' */
#define AFF_DISPLACE 53            /* displacement - 50% concealment */
#define AFF_SPELL_MANTLE 54        /* spell absorbtion defense */
#define AFF_CONFUSED 55            /* confused, taking random actions */
#define AFF_REFUGE 56              /* refuge from danger - effectively stealthed */
#define AFF_SPELL_TURNING 57       /* able to deflect an opponents offensive spell! */
#define AFF_MIND_BLANK 58          /* mind blanked from harsh enchantments */
#define AFF_SHADOW_SHIELD 59       /* surrounded by powerful defensive shadow magic */
#define AFF_TIME_STOPPED 60        /* all non-offensive spells are free actions! */
#define AFF_BRAVERY 61             /* immune to fear */
#define AFF_FREE_MOVEMENT 62       /* able to resist movement impending effects */
#define AFF_FAERIE_FIRE 63         /* surrounded by purple flame */
#define AFF_BATTLETIDE 64          /* powerful physical presence */
#define AFF_SPELL_RESISTANT 65     /* bonus to resisting spells */
#define AFF_DIM_LOCK 66            // locked to current plane (can't teleport)
#define AFF_DEATH_WARD 67          /* warded from death effects */
#define AFF_SPELLBATTLE 68         /* arcana golem spellbattle mode */
#define AFF_VAMPIRIC_TOUCH 69      // will make next attack vampiric
#define AFF_BLACKMANTLE 70         // stop normal regen, reduce healing
#define AFF_DANGERSENSE 71         // sense aggro in surround rooms
#define AFF_SAFEFALL 72            // reduce damage from falling
#define AFF_TOWER_OF_IRON_WILL 73  // reduce psionic damage (no effect yet)
#define AFF_INERTIAL_BARRIER 74    // absorb damage based on psp
#define AFF_NOTELEPORT 75          // make target not reachable via teleport
/* works in progress */
#define AFF_MAX_DAMAGE 76   // enhance next attack/spell/etc (no affect yet)
#define AFF_IMMATERIAL 77   // no physical body (ghost-like)
#define AFF_CAGE 78         // can't interact/be-interacted with
#define AFF_MAGE_FLAME 79   // light up an individual
#define AFF_DARKVISION 80   // perfect vision day/night
#define AFF_BODYWEAPONRY 81 // martial arts
#define AFF_FARSEE 82       // can see outside of room
#define AFF_MENZOCHOKER 83  // special object affect
/** Total number of affect flags not including the don't use flag. */
// don't forget to add to constants.c!
#define AFF_RAPID_SHOT 84  /* Rapid Shot Mode (FEAT_RAPID_SHOT) */
#define AFF_DAZED 85       /* Dazed*/
#define AFF_FLAT_FOOTED 86 /* caught off guard! */

#define AFF_DUAL_WIELD 87        /* Dual wield mode */
#define AFF_FLURRY_OF_BLOWS 88   /* Flurry of blows mode */
#define AFF_COUNTERSPELL 89      /* Counterspell mode */
#define AFF_DEFENSIVE_CASTING 90 /* Defensive casting mode */
#define AFF_WHIRLWIND_ATTACK 91  /*  Whirlwind attack mode */

#define AFF_CHARGING 92      /* charging in combat */
#define AFF_WILD_SHAPE 93    /* wildshape, shapechange */
#define AFF_FEINTED 94       /* flat-footed */
#define AFF_PINNED 95        /* pinned to the ground (grapple) */
#define AFF_MIRROR_IMAGED 96 /* duplicate illusions of self! */
#define AFF_WARDED 97        /* warded (damage protection) */
#define AFF_ENTANGLED 98     /* entangled (can't move) */
#define AFF_ACROBATIC                                                                              \
  99                               /* acrobatic!  currently used for druid jump \ \ \ \
                                      spell, possible expansion to follow */
#define AFF_BLINKING 100           /* in a state of blinking between prime/eth */
#define AFF_AWARE 101              /* aware - too aware to be backstabed */
#define AFF_CRIPPLING_CRITICAL 102 /* duelist crippling critical affection */
#define AFF_LEVITATE 103           /**< Char can float above the ground */
#define AFF_BLEED                                                                                  \
  104 /* character suffers bleed damage each round unless healed by treatinjury or another healing effect. */
#define AFF_STAGGERED                                                                              \
  105 /* A staggered character has a 50% chance to fail a spell or a single melee attack */
#define AFF_DAZZLED 106 /* suffers -1 to attacks and perception checks */
#define AFF_SHAKEN                                                                                 \
  107 // fear/mind effect.  -2 to attack rols, saving throws, skill checks and ability checks
#define AFF_ESHIELD 108 // electric shield - reflect damage
#define AFF_SICKENED                                                                               \
  109 // applies sickened status. -2 penalty to attack rolls, weapon damage, saving throws, skill checks and ability checks
#define AFF_SILENCED 110       // silenced, can't speak or cast spells
#define AFF_HIDE_ALIGNMENT 111 // alignment can't be detected
#define AFF_WIND_WALL 112      // surrounded by a wall of wind
#define AFF_FEAR_AURA 113
#define AFF_SPIDER_CLIMB 114
#define AFF_DEADLY_AIM 115  // used to determine if using deadly aim feat benefits.
#define AFF_ACID_COAT 116   /**< (R) Char is covered in acid */
#define AFF_REPULSION 117   // A field of repulsion is around person
#define AFF_ON_FIRE 118     // person is on fire
#define AFF_FLAME_BLADE 119 // melee hits deal 1d6 fire damage extra
#define AFF_SICKENING_AURA 120
#define AFF_RAPID_BUFF 121     // increases buff speed
#define AFF_CRIPPLED 122       // crippled - movement speed halved, chance to fail movement
#define AFF_ENCASED_IN_ICE 123 // encased in ice - paralyzed, immune to cold damage, DR 5/-
#define AFF_NEXTATTACK_STUN                                                                        \
  124                       // next attack will attempt to stun the target (Berserker Stunning Blow)
#define AFF_HIVE_MARKED 125 // marked by Hive Commander - gives +3 DC to further telepathy powers
#define AFF_PERFECT_DEFLECTION_ACTIVE                                                              \
  126 // ready to deflect next attack (Psionicist Perfect Deflection)

/*---*/
#define NUM_AFF_FLAGS 127

// we've run out of AFF_ flag slots, caps at 128, so time to make AFF2_ flags
/* Affect2 bits: used in char_data.char_specials.saved.affected2_by */
#define AFF2_DONTUSE 0         /**< DON'T USE! */
#define AFF2_MAGIC_ATTACKS 1   // summon/creature attacks count as magic for DR purposes
#define AFF2_COWERING 2        // One fear step more grave than frightened
#define AFF2_ROL_SLOW_POISON 3 // RoL compatibility: reduced poison intensity
#define AFF2_ROL_DOCILE 4      // RoL compatibility: does not assist allies

#define NUM_AFF2_FLAGS 5

/********************************/
/* add aff_ flag?  don't forget to add to:
   1)  places in code the affect will directly modify values
   2)  get_eq_score() in act.wizard.c - value of this affection on an object
   3)  constants.c:  const char *affected_bits
                     const char *affected_bit_descs */

/* Bonus types */
#define BONUS_TYPE_UNDEFINED 0                 /* Undefined bonus type (stacks) */
#define BONUS_TYPE_ALCHEMICAL 1                /* Alchemical bonus : potion/food/chemical */
#define BONUS_TYPE_ARMOR 2                     /* Armor bonus : +/- AC */
#define BONUS_TYPE_CIRCUMSTANCE 3              /* Circumstance Bonus (stacks) */
#define BONUS_TYPE_COMPETENCE 4                /* Competence bonus : skills, etc. */
#define BONUS_TYPE_DEFLECTION 5                /* Deflection bonus : + AC usually */
#define BONUS_TYPE_DODGE 6                     /* Dodge bonus : + AC usually */
#define BONUS_TYPE_ENHANCEMENT 7               /* Enhancement bonus : weapon/armor */
#define BONUS_TYPE_INHERENT 8                  /* Inherent bonus : powerful magic */
#define BONUS_TYPE_INSIGHT 9                   /* Insight bonus */
#define BONUS_TYPE_LUCK 10                     /* Luck bonus */
#define BONUS_TYPE_MORALE 11                   /* Morale bonus */
#define BONUS_TYPE_NATURALARMOR 12             /* Natural Armor bonus : + AC */
#define BONUS_TYPE_PROFANE 13                  /* Profane bonus : evil */
#define BONUS_TYPE_RACIAL 14                   /* Racial bonus */
#define BONUS_TYPE_RESISTANCE 15               /* Resistance bonus : saves */
#define BONUS_TYPE_SACRED 16                   /* Sacred Bonus : good */
#define BONUS_TYPE_SHIELD 17                   /* Shield bonus */
#define BONUS_TYPE_SIZE 18                     /* Size bonus */
#define BONUS_TYPE_TRAIT 19                    /* Character Trait bonus */
#define BONUS_TYPE_FOOD 20                     // For food items only.
#define BONUS_TYPE_DRINK 21                    // For drink items only.
#define BONUS_TYPE_EIDOLON 22                  // For eidolons only
#define BONUS_TYPE_UNIVERSAL 23                // stacks with everything, including itself
#define BONUS_TYPE_ALCHEMIST_QUINTESSENTIAL 24 /* Alchemist Quintessential Extraction stacking */
/**/
#define NUM_BONUS_TYPES 25
/****/

/* Modes of connectedness: used by descriptor_data.state 		*/
#define CON_PLAYING 0       /**< Playing - Nominal state 		*/
#define CON_CLOSE 1         /**< User disconnect, remove character.	*/
#define CON_GET_NAME 2      /**< Login with name */
#define CON_NAME_CNFRM 3    /**< New character, confirm name */
#define CON_PASSWORD 4      /**< Login with password */
#define CON_NEWPASSWD 5     /**< New character, create password */
#define CON_CNFPASSWD 6     /**< New character, confirm password */
#define CON_QSEX 7          /**< Choose character sex */
#define CON_QCLASS 8        /**< Choose character class */
#define CON_RMOTD 9         /**< Reading the message of the day */
#define CON_MENU 10         /**< At the main menu */
#define CON_PLR_DESC 11     /**< Enter a new character description prompt */
#define CON_CHPWD_GETOLD 12 /**< Changing passwd: Get old		*/
#define CON_CHPWD_GETNEW 13 /**< Changing passwd: Get new */
#define CON_CHPWD_VRFY 14   /**< Changing passwd: Verify new password */
#define CON_DELCNF1 15      /**< Character Delete: Confirmation 1		*/
#define CON_DELCNF2 16      /**< Character Delete: Confirmation 2		*/
#define CON_DISCONNECT 17   /**< In-game link loss (leave character)	*/
#define CON_OEDIT 18        /**< OLC mode - object editor		*/
#define CON_REDIT 19        /**< OLC mode - room editor		*/
#define CON_ZEDIT 20        /**< OLC mode - zone info editor		*/
#define CON_MEDIT 21        /**< OLC mode - mobile editor		*/
#define CON_SEDIT 22        /**< OLC mode - shop editor		*/
#define CON_TEDIT 23        /**< OLC mode - text editor		*/
#define CON_CEDIT 24        /**< OLC mode - conf editor		*/
#define CON_AEDIT 25        /**< OLC mode - social (action) edit      */
#define CON_TRIGEDIT 26     /**< OLC mode - trigger edit              */
#define CON_HEDIT 27        /**< OLC mode - help edit */
#define CON_QEDIT 28        /**< OLC mode - quest edit */
#define CON_PREFEDIT 29     /**< OLC mode - preference edit */
#define CON_IBTEDIT 30      /**< OLC mode - idea/bug/typo edit */
#define CON_GET_PROTOCOL 31 /**< Used at log-in while attempting to get protocols > */
#define CON_QRACE 32        /**< Choose character race */
#define CON_CLANEDIT 33     /**< OLC mode - clan edit */
#define CON_MSGEDIT 34      /**< OLC mode - message editor */
#define CON_STUDY 35        /**< OLC mode - sorc-spells-known editor */
#define CON_QCLASS_HELP 36  /**< help info during char creation */
#define CON_QALIGN 37       /**< alignment selection in char creation */
#define CON_QRACE_HELP 38   /**< help info (race) during char creation */
#define CON_HLQEDIT 39      /**< homeland-port quest editor */
#define CON_CRAFTEDIT 40    /**< crafts system */
#define CON_QSTATS 41       /**< Point-buy system for stats */
/* Account connection states - Ornir Oct 20, 2014 */
#define CON_ACCOUNT_NAME 42
#define CON_ACCOUNT_NAME_CONFIRM 43
#define CON_ACCOUNT_MENU 44
#define CON_ACCOUNT_ADD 45
#define CON_ACCOUNT_ADD_PWD 46
#define CON_HSEDIT 47          /* OLC mode - house edit      .*/
#define CON_NEWMAIL 48         // new mail system mail composition
#define CON_CONFIRM_PREMADE 49 // premade build selection
#define CON_IEDIT 50
#define CON_QREGION 51
#define CON_QREGION_HELP 52

// character description system
#define CON_GEN_DESCS_INTRO 53         /* Introduction text for generic short descs */
#define CON_GEN_DESCS_DESCRIPTORS_1 54 /* Set descriptor 1 for generic short descs */
#define CON_GEN_DESCS_DESCRIPTORS_2 55 /* Set descriptor 2 for generic short descs */
#define CON_GEN_DESCS_ADJECTIVES_1 56  /* Set adjective 1 for generic short descs */
#define CON_GEN_DESCS_ADJECTIVES_2 57  /* Set adjective 2 for generic short descs */
#define CON_GEN_DESCS_MENU 58          /* Generic short desc menu */
#define CON_GEN_DESCS_MENU_PARSE 59    /* Decide what to do from generic short desc menu choice */

#define CON_PLR_BG 60

/* OLC States range - used by IS_IN_OLC and IS_PLAYING */
#define FIRST_OLC_STATE CON_OEDIT    /**< The first CON_ state that is an OLC */
#define LAST_OLC_STATE CON_CRAFTEDIT /**< The last CON_ state that is an OLC  */

#define CON_SETPREFS 61

#define CON_CHAR_RP_MENU 62
#define CON_BACKGROUND_ARCHTYPE 63
#define CON_BACKGROUND_ARCHTYPE_CONFIRM 64
#define CON_CHARACTER_GOALS_IDEAS 65
#define CON_CHARACTER_GOALS_ENTER 66
#define CON_CHARACTER_PERSONALITY_IDEAS 67
#define CON_CHARACTER_PERSONALITY_ENTER 68
#define CON_CHARACTER_IDEALS_IDEAS 69
#define CON_CHARACTER_IDEALS_ENTER 70
#define CON_CHARACTER_BONDS_IDEAS 71
#define CON_CHARACTER_BONDS_ENTER 72
#define CON_CHARACTER_FLAWS_IDEAS 73
#define CON_CHARACTER_FLAWS_ENTER 74
#define CON_CHARACTER_AGE_SELECT 75
#define CON_CHARACTER_FACTION_SELECT 76
#define CON_CHARACTER_HOMETOWN_SELECT 77
#define CON_CHARACTER_DEITY_SELECT 78
#define CON_CHARACTER_DEITY_CONFIRM 79
#define CON_CHAR_RP_DECIDE 80

/* Board system connection states */
#define CON_BOARD_TITLE 81      /**< Getting title for board post */
#define CON_BOARD_BODY 82       /**< Getting body for board post (handled by string editor) */
#define CON_BOARD_POST 83       /**< Board post completion */
#define CON_BOARD_POST_ABORT 84 /**< Board post aborted */
#define CON_BEDIT 85            /**< OLC mode - board editor */
#define CON_QUIT_REASON 86      /**< Quit feedback prompt */

#define CON_SCREEN_READER 87 /**< Early character output preference */

#define NUM_CON_STATES 88

/* Character equipment positions: used as index for char_data.equipment[] */
/* NOTE: Don't confuse these constants with the ITEM_ bitvectors
 which control the valid places you can wear a piece of equipment.
 For example, there are two neck positions on the player, and items
 only get the generic neck type. */
#define WEAR_LIGHT 0          /**< Equipment Location Light */
#define WEAR_FINGER_R 1       /**< Equipment Location Right Finger */
#define WEAR_FINGER_L 2       /**< Equipment Location Left Finger */
#define WEAR_NECK_1 3         /**< Equipment Location Neck #1 */
#define WEAR_NECK_2 4         /**< Equipment Location Neck #2 */
#define WEAR_BODY 5           /**< Equipment Location Body */
#define WEAR_HEAD 6           /**< Equipment Location Head */
#define WEAR_LEGS 7           /**< Equipment Location Legs */
#define WEAR_FEET 8           /**< Equipment Location Feet */
#define WEAR_HANDS 9          /**< Equipment Location Hands */
#define WEAR_ARMS 10          /**< Equipment Location Arms */
#define WEAR_SHIELD 11        /**< Equipment Location Shield */
#define WEAR_ABOUT 12         /**< Equipment Location about body (like a cape)*/
#define WEAR_WAIST 13         /**< Equipment Location Waist */
#define WEAR_WRIST_R 14       /**< Equipment Location Right Wrist */
#define WEAR_WRIST_L 15       /**< Equipment Location Left Wrist */
#define WEAR_WIELD_1 16       /**< Equipment Location Weapon */
#define WEAR_HOLD_1 17        /**< Equipment Location held in offhand */
#define WEAR_WIELD_OFFHAND 18 // off-hand weapon
#define WEAR_HOLD_2 19        // off-hand held
#define WEAR_WIELD_2H 20      // two-hand weapons
#define WEAR_HOLD_2H 21       // two-hand held
#define WEAR_FACE 22          // equipment location face
#define WEAR_AMMO_POUCH 23    // ammo pouch (for ranged weapons)
#define WEAR_EAR_R 24         /* worn on/in right ear */
#define WEAR_EAR_L 25         /* worn on/in left ear */
#define WEAR_EYES 26          /* worn in/over eye(s) */
#define WEAR_BADGE 27         /* attached to your body armor as a badge */
#define WEAR_SHOULDERS 28     /* currently unused; reserved for compatibility */
#define WEAR_ANKLE_R 29       /* currently unused; reserved for compatibility */
#define WEAR_ANKLE_L 30       /* currently unused; reserved for compatibility */
#define WEAR_SHEATH 31        /* currently unused; reserved for compatibility */
#define WEAR_INSTRUMENT 32
/* Currently unused crafting-tool slots; reserved and hidden from the equipment command. */
#define WEAR_CRAFT_SICKLE 33        /* harvesting sickle (gathering) */
#define WEAR_CRAFT_AXE 34           /* chopping axe (forestry) */
#define WEAR_CRAFT_KNIFE 35         /* skinning knife (hunting, leatherworking) */
#define WEAR_CRAFT_PICKAXE 36       /* pickaxe (mining) */
#define WEAR_CRAFT_ALCHEMY 37       /* alchemy set (alchemy) */
#define WEAR_CRAFT_ARMOR_HAMMER 38  /* armorsmith's hammer (armorsmithing) */
#define WEAR_CRAFT_JEWEL_PLIERS 39  /* jewel's pliers (jewelcraft) */
#define WEAR_CRAFT_NEEDLE 40        /* sewing needle (tailoring) */
#define WEAR_CRAFT_WEAPON_HAMMER 41 /* weaponsmith's hammer (weaponsmithing) */
#define WEAR_ON_BACK 42             /* currently unused; reserved for compatibility */
#define WEAR_TAIL 43                /* worn on the tail */
/* Lower-arm positions: a second weapon pair and the doubled limb slots, open
 * from three or four arms (wear_slot_arms_needed()).  Appended so every older
 * position and saved Loc stays fixed. */
#define WEAR_WIELD_3 44    /* third hand weapon */
#define WEAR_WIELD_4 45    /* fourth hand weapon */
#define WEAR_WIELD_2H_2 46 /* two-hand weapon, second pair */
#define WEAR_ARMS_2 47     /* lower arms */
#define WEAR_HANDS_2 48    /* lower hands */
#define WEAR_WRIST_R2 49   /* lower right wrist */
#define WEAR_WRIST_L2 50   /* lower left wrist */
/** Total number of available equipment lcoations */
#define NUM_WEARS 51
/**/

/* ranged combat */
#define RANGED_BOW 0
#define RANGED_CROSSBOW 1
/**/
#define NUM_RANGED_WEAPONS 2

/* ranged combat */
#define MISSILE_ARROW 0
#define MISSILE_BOLT 1
/**/
#define NUM_RANGED_MISSILES 2

#define NODAZE_COOLDOWN_TIMER 20

/***************************************/
/* Feats defined below up to MAX_FEATS */
#define FEAT_UNDEFINED 0
#define FEAT_ALERTNESS 1
#define FEAT_SEEKER_ARROW 2 // arcane archer
#define FEAT_ARMOR_PROFICIENCY_HEAVY 3
#define FEAT_ARMOR_PROFICIENCY_LIGHT 4
#define FEAT_ARMOR_PROFICIENCY_MEDIUM 5
#define FEAT_BLIND_FIGHT 6
#define FEAT_BREW_POTION 7
#define FEAT_CLEAVE 8
#define FEAT_COMBAT_CASTING 9
#define FEAT_COMBAT_REFLEXES 10
#define FEAT_CRAFT_MAGICAL_ARMS_AND_ARMOR 11
#define FEAT_CRAFT_ROD 12
#define FEAT_CRAFT_STAFF 13
#define FEAT_CRAFT_WAND 14
#define FEAT_CRAFT_WONDEROUS_ITEM 15
#define FEAT_DEFLECT_ARROWS 16 // monk, etc
#define FEAT_DODGE 17
#define FEAT_EMPOWER_SPELL 18
#define FEAT_ENDURANCE 19
#define FEAT_ENLARGE_SPELL 20
#define FEAT_QUICK_TO_MASTER 21
#define FEAT_NATURAL_TRACKER 22
#define FEAT_EXTEND_SPELL 23
#define FEAT_EXTRA_TURNING 24
#define FEAT_FAR_SHOT 25
#define FEAT_FORGE_RING 26
#define FEAT_GREAT_CLEAVE 27
#define FEAT_GREAT_FORTITUDE 28
#define FEAT_HEIGHTEN_SPELL 29
#define FEAT_IMPROVED_BULL_RUSH 30
#define FEAT_IMPROVED_CRITICAL 31
#define FEAT_RAGE 32
#define FEAT_FAST_MOVEMENT 33
#define FEAT_LAYHANDS 34 // paladin
#define FEAT_AURA_OF_GOOD 35
#define FEAT_AURA_OF_COURAGE 36
#define FEAT_DIVINE_GRACE 37 // paladin
#define FEAT_SMITE_EVIL 38
#define FEAT_REMOVE_DISEASE 39
#define FEAT_DIVINE_HEALTH 40
#define FEAT_TURN_UNDEAD 41
#define FEAT_DETECT_EVIL 42
#define FEAT_SKILLED 43
#define FEAT_IMPROVED_REACTION 44
#define FEAT_ENHANCED_MOBILITY 45
#define FEAT_GRACE 46
#define FEAT_PRECISE_STRIKE 47
#define FEAT_ACROBATIC_CHARGE 48 // duelist
#define FEAT_ELABORATE_PARRY 49  // duelist
#define FEAT_DAMAGE_REDUCTION 50
#define FEAT_GREATER_RAGE 51
#define FEAT_MIGHTY_RAGE 52
#define FEAT_TIRELESS_RAGE 53
#define FEAT_ARMORED_MOBILITY 54
#define FEAT_SLEEP_ENCHANTMENT_IMMUNITY 55
#define FEAT_KEEN_SENSES 56
#define FEAT_RESISTANCE_TO_ENCHANTMENTS 57
#define FEAT_RALLYING_CRY 58
#define FEAT_POISON_BITE 59
#define FEAT_POISON_RESIST 60
#define FEAT_IMPROVED_DISARM 61
#define FEAT_IMPROVED_INITIATIVE 62
#define FEAT_IMPROVED_TRIP 63
#define FEAT_IMPROVED_TWO_WEAPON_FIGHTING 64
#define FEAT_IMPROVED_UNARMED_STRIKE 65
#define FEAT_IRON_WILL 66
#define FEAT_ELF_RACIAL_ADJUSTMENT 67 // elf
#define FEAT_LIGHTNING_REFLEXES 68
#define FEAT_MARTIAL_WEAPON_PROFICIENCY 69
#define FEAT_MAXIMIZE_SPELL 70
#define FEAT_MOBILITY 71
#define FEAT_MOUNTED_ARCHERY 72
#define FEAT_MOUNTED_COMBAT 73
#define FEAT_POINT_BLANK_SHOT 74
#define FEAT_POWER_ATTACK 75
#define FEAT_PRECISE_SHOT 76
#define FEAT_QUICK_DRAW 77
#define FEAT_QUICKEN_SPELL 78
#define FEAT_RAPID_SHOT 79
#define FEAT_RIDE_BY_ATTACK 80
#define FEAT_STABILITY 81 // dwarf?
#define FEAT_SCRIBE_SCROLL 82
#define FEAT_SONG_OF_FOCUSED_MIND 83 // bard
#define FEAT_SHOT_ON_THE_RUN 84
#define FEAT_SILENT_SPELL 85
#define FEAT_SIMPLE_WEAPON_PROFICIENCY 86
#define FEAT_SKILL_FOCUS 87
#define FEAT_SPELL_FOCUS 88
#define FEAT_SONG_OF_FEAR 89        // bard
#define FEAT_SONG_OF_ROOTING 90     // bard
#define FEAT_SONG_OF_THE_MAGI 91    // bard
#define FEAT_SONG_OF_HEALING 92     // bard
#define FEAT_DANCE_OF_PROTECTION 93 // bard
#define FEAT_SONG_OF_FLIGHT 94      // bard
#define FEAT_SONG_OF_HEROISM 95     // bard
#define FEAT_SPELL_MASTERY 96
#define FEAT_SPELL_PENETRATION 97
#define FEAT_SPIRITED_CHARGE 98
#define FEAT_SPRING_ATTACK 99
#define FEAT_STILL_SPELL 100
#define FEAT_STUNNING_FIST 101 // monk
#define FEAT_SUNDER 102
#define FEAT_TOUGHNESS 103
#define FEAT_TRACK 104
#define FEAT_TRAMPLE 105
#define FEAT_TWO_WEAPON_FIGHTING 106
#define FEAT_WEAPON_FINESSE 107
#define FEAT_SPELL_HARDINESS 108
#define FEAT_COMBAT_TRAINING_VS_GIANTS 109
#define FEAT_CANNY_DEFENSE 110
#define FEAT_DWARF_RACIAL_ADJUSTMENT 111
#define FEAT_ORATORY_OF_REJUVENATION 112
#define FEAT_SHADOW_HOPPER 113              // halfling
#define FEAT_LUCKY 114                      // halfling
#define FEAT_HALFLING_RACIAL_ADJUSTMENT 115 // halfling
#define FEAT_INDOMITABLE_WILL 116
#define FEAT_UNCANNY_DODGE 117
#define FEAT_IMPROVED_UNCANNY_DODGE 118
#define FEAT_TRAP_SENSE 119
#define FEAT_UNARMED_STRIKE 120
#define FEAT_STILL_MIND 121
#define FEAT_KI_STRIKE 122                  // monk
#define FEAT_SLOW_FALL 123                  // monk
#define FEAT_PURITY_OF_BODY 124             // monk
#define FEAT_WHOLENESS_OF_BODY 125          // monk
#define FEAT_DIAMOND_BODY 126               // monk
#define FEAT_GREATER_FLURRY 127             // monk
#define FEAT_ABUNDANT_STEP 128              // monk
#define FEAT_DIAMOND_SOUL 129               // monk
#define FEAT_QUIVERING_PALM 130             // monk
#define FEAT_TIMELESS_BODY 131              // monk
#define FEAT_TONGUE_OF_THE_SUN_AND_MOON 132 // monk
#define FEAT_EMPTY_BODY 133                 // monk
#define FEAT_PERFECT_SELF 134               // monk
#define FEAT_SUMMON_FAMILIAR 135
#define FEAT_TRAPFINDING 136
#define FEAT_WEAPON_FOCUS 137
#define FEAT_HONORABLE_WILL 138
#define FEAT_INFRAVISION 139
#define FEAT_FLURRY_OF_BLOWS 140
#define FEAT_IMPROVED_WEAPON_FINESSE 141
#define FEAT_HALF_BLOOD 142
#define FEAT_UNBREAKABLE_WILL 143
#define FEAT_ACT_OF_FORGETFULNESS 144
#define FEAT_DETECT_GOOD 145
#define FEAT_SMITE_GOOD 146
#define FEAT_AURA_OF_EVIL 147
#define FEAT_DARK_BLESSING 148
#define FEAT_SONG_OF_REVELATION 149
#define FEAT_HALF_ORC_RACIAL_ADJUSTMENT 150 // half orc
#define FEAT_RESISTANCE_TO_ILLUSIONS 151
#define FEAT_ILLUSION_AFFINITY 152
#define FEAT_ARMORED_SPELLCASTING 153
#define FEAT_TINKER_FOCUS 154
#define FEAT_GNOME_RACIAL_ADJUSTMENT 155
#define FEAT_TROLL_REGENERATION 156
#define FEAT_WEAKNESS_TO_FIRE 157
#define FEAT_IMPROVED_TAUNTING 158
#define FEAT_IMPROVED_INSTIGATION 159
#define FEAT_IMPROVED_INTIMIDATION 160
#define FEAT_FAVORED_ENEMY 161
#define FEAT_WILD_EMPATHY 162
#define FEAT_COMBAT_STYLE 163
#define FEAT_ANIMAL_COMPANION 164
#define FEAT_IMPROVED_COMBAT_STYLE 165
#define FEAT_WOODLAND_STRIDE 166
#define FEAT_WEAPON_SPECIALIZATION 167
#define FEAT_SWIFT_TRACKER 168
#define FEAT_COMBAT_STYLE_MASTERY 169
#define FEAT_CAMOUFLAGE 170
#define FEAT_HIDE_IN_PLAIN_SIGHT 171
#define FEAT_NATURE_SENSE 172
#define FEAT_TRACKLESS_STEP 173
#define FEAT_RESIST_NATURES_LURE 174
#define FEAT_WILD_SHAPE 175   // level 4
#define FEAT_WILD_SHAPE_2 176 // level 6
#define FEAT_VENOM_IMMUNITY 177
#define FEAT_WILD_SHAPE_3 178 // level 8
#define FEAT_WILD_SHAPE_4 179 // level 10
#define FEAT_THOUSAND_FACES 180
#define FEAT_WILD_SHAPE_5 181 // level 12
#define FEAT_SAP 182
#define FEAT_GREATER_DISARM 183
#define FEAT_FAVORED_ENEMY_AVAILABLE 184
#define FEAT_CALL_MOUNT 185
#define FEAT_ABLE_LEARNER 186
#define FEAT_EXTEND_RAGE 187
#define FEAT_EXTRA_RAGE 188
#define FEAT_FAST_HEALER 189
#define FEAT_DEFENSIVE_STANCE 190
#define FEAT_MOBILE_DEFENSE 191
#define FEAT_WEAPON_OF_CHOICE 192
#define FEAT_UNSTOPPABLE_STRIKE 193
#define FEAT_INCREASED_MULTIPLIER 194
#define FEAT_CRITICAL_SPECIALIST 195
#define FEAT_SUPERIOR_WEAPON_FOCUS 196
#define FEAT_WHIRLWIND_ATTACK 197
#define FEAT_WEAPON_PROFICIENCY_DRUID 198
#define FEAT_WEAPON_PROFICIENCY_ROGUE 199
#define FEAT_WEAPON_PROFICIENCY_MONK 200
#define FEAT_WEAPON_PROFICIENCY_WIZARD 201
#define FEAT_WEAPON_PROFICIENCY_ELF 202
#define FEAT_ARMOR_PROFICIENCY_SHIELD 203
#define FEAT_SNEAK_ATTACK 204
#define FEAT_EVASION 205
#define FEAT_IMPROVED_EVASION 206
#define FEAT_ACROBATIC 207
#define FEAT_AGILE 208
#define FEAT_ANIMAL_AFFINITY 209
#define FEAT_ATHLETIC 210
#define FEAT_AUGMENT_SUMMONING 211
#define FEAT_COMBAT_EXPERTISE 212
#define FEAT_DECEITFUL 213
#define FEAT_DEFT_HANDS 214
#define FEAT_DIEHARD 215
#define FEAT_DILIGENT 216
#define FEAT_ESCHEW_MATERIALS 217
#define FEAT_EXOTIC_WEAPON_PROFICIENCY 218
#define FEAT_GREATER_SPELL_FOCUS 219
#define FEAT_GREATER_SPELL_PENETRATION 220
#define FEAT_GREATER_TWO_WEAPON_FIGHTING 221
#define FEAT_GREATER_WEAPON_FOCUS 222
#define FEAT_GREATER_WEAPON_SPECIALIZATION 223
#define FEAT_IMPROVED_COUNTERSPELL 224
#define FEAT_IMPROVED_FAMILIAR 225
#define FEAT_IMPROVED_FEINT 226
#define FEAT_IMPROVED_GRAPPLE 227
#define FEAT_IMPROVED_OVERRUN 228
#define FEAT_IMPROVED_PRECISE_SHOT 229
#define FEAT_IMPROVED_SHIELD_PUNCH 230
#define FEAT_IMPROVED_SUNDER 231
#define FEAT_IMPROVED_TURNING 232
#define FEAT_INVESTIGATOR 233
#define FEAT_MAGICAL_APTITUDE 234
#define FEAT_MANYSHOT 235
#define FEAT_NATURAL_SPELL 236
#define FEAT_NEGOTIATOR 237
#define FEAT_NIMBLE_FINGERS 238
#define FEAT_PERSUASIVE 239
#define FEAT_RAPID_RELOAD 240
#define FEAT_SELF_SUFFICIENT 241
#define FEAT_STEALTHY 242
#define FEAT_ARMOR_PROFICIENCY_TOWER_SHIELD 243
#define FEAT_TWO_WEAPON_DEFENSE 244
#define FEAT_WIDEN_SPELL 245
#define FEAT_CRIPPLING_STRIKE 246
#define FEAT_DEFENSIVE_ROLL 247
#define FEAT_OPPORTUNIST 248
#define FEAT_WEAKNESS_TO_ACID 249
#define FEAT_SLIPPERY_MIND 250
#define FEAT_NATURAL_ARMOR_INCREASE 251
#define FEAT_SNATCH_ARROWS 252
#define FEAT_STRENGTH_BOOST 253
#define FEAT_CLAWS_AND_BITE 254
#define FEAT_BREATH_WEAPON 255
#define FEAT_BLINDSENSE 256
#define FEAT_CONSTITUTION_BOOST 257
#define FEAT_INTELLIGENCE_BOOST 258
#define FEAT_WINGS 259
#define FEAT_DRAGON_APOTHEOSIS 260
#define FEAT_CHARISMA_BOOST 261
#define FEAT_SLEEP_PARALYSIS_IMMUNITY 262
#define FEAT_ELEMENTAL_IMMUNITY 263
#define FEAT_BARDIC_MUSIC 264
#define FEAT_BARDIC_KNOWLEDGE 265
#define FEAT_COUNTERSONG 266
#define FEAT_IMBUE_ARROW 267
#define FEAT_ARROW_OF_DEATH 268
#define FEAT_AC_BONUS 269
#define FEAT_FEARLESS_DEFENSE 270
#define FEAT_IMMOBILE_DEFENSE 271
#define FEAT_DR_DEFENSE 272
#define FEAT_RENEWED_DEFENSE 273
#define FEAT_SMASH_DEFENSE 274
#define FEAT_ULTRAVISION 275
#define FEAT_LINGERING_SONG 276
#define FEAT_EXTRA_MUSIC 277
#define FEAT_EXCEPTIONAL_TURNING 278
#define FEAT_IMPROVED_POWER_ATTACK 279
#define FEAT_MONKEY_GRIP 280
#define FEAT_FAST_CRAFTER 281
#define FEAT_PROFICIENT_CRAFTER 282
#define FEAT_PROFICIENT_HARVESTER 283
#define FEAT_SCAVENGE 284
#define FEAT_MASTERWORK_CRAFTING 285
#define FEAT_ELVEN_CRAFTING 286
#define FEAT_DWARVEN_CRAFTING 287
#define FEAT_BRANDING 288
#define FEAT_DRACONIC_CRAFTING 289
#define FEAT_LEARNED_CRAFTER 290
#define FEAT_POISON_USE 291
#define FEAT_DEATH_ATTACK 292 // assassin
#define FEAT_POISON_SAVE_BONUS 293
#define FEAT_GREAT_STRENGTH 294
#define FEAT_GREAT_DEXTERITY 295
#define FEAT_GREAT_CONSTITUTION 296
#define FEAT_GREAT_WISDOM 297
#define FEAT_GREAT_INTELLIGENCE 298
#define FEAT_GREAT_CHARISMA 299
#define FEAT_ARMOR_SKIN 300
#define FEAT_FAST_HEALING 301
#define FEAT_FASTER_MEMORIZATION 302
#define FEAT_EMPOWERED_MAGIC 303
#define FEAT_ENHANCED_SPELL_DAMAGE 304
#define FEAT_ENHANCE_SPELL 305
#define FEAT_GREAT_SMITING 306
#define FEAT_DIVINE_MIGHT 307
#define FEAT_DIVINE_SHIELD 308
#define FEAT_DIVINE_VENGEANCE 309
#define FEAT_PERFECT_TWO_WEAPON_FIGHTING 310
#define FEAT_EPIC_DODGE 311
#define FEAT_IMPROVED_SNEAK_ATTACK 312
#define FEAT_SHRUG_DAMAGE 313
#define FEAT_HASTE 314
#define FEAT_DEITY_WEAPON_PROFICIENCY 315
#define FEAT_ENERGY_RESISTANCE 316
#define FEAT_EPIC_SKILL_FOCUS 317
#define FEAT_EPIC_SPELLCASTING 318
#define FEAT_POWER_CRITICAL 319
#define FEAT_IMPROVED_NATURAL_WEAPON 320
#define FEAT_BONE_ARMOR 321
#define FEAT_ANIMATE_DEAD 322
#define FEAT_UNDEAD_FAMILIAR 323
#define FEAT_SUMMON_UNDEAD 324
#define FEAT_SUMMON_GREATER_UNDEAD 325
#define FEAT_TOUCH_OF_UNDEATH 326
#define FEAT_ESSENCE_OF_UNDEATH 327
#define FEAT_DIVINE_BOND 328
#define FEAT_COMBAT_CHALLENGE 329
#define FEAT_IMPROVED_COMBAT_CHALLENGE 330
#define FEAT_GREATER_COMBAT_CHALLENGE 331
#define FEAT_EPIC_COMBAT_CHALLENGE 332
#define FEAT_BLEEDING_ATTACK 333 // assassin ?
#define FEAT_POWERFUL_SNEAK 334
#define FEAT_ARMOR_SPECIALIZATION_LIGHT 335
#define FEAT_ARMOR_SPECIALIZATION_MEDIUM 336
#define FEAT_ARMOR_SPECIALIZATION_HEAVY 337
#define FEAT_WEAPON_MASTERY 338
#define FEAT_WEAPON_FLURRY 339
#define FEAT_WEAPON_SUPREMACY 340
#define FEAT_ROBILARS_GAMBIT 341
#define FEAT_KNOCKDOWN 342
#define FEAT_EPIC_TOUGHNESS 343
#define FEAT_AUTOMATIC_QUICKEN_SPELL 344
#define FEAT_ENHANCE_ARROW_MAGIC 345
#define FEAT_ENHANCE_ARROW_ELEMENTAL 346
#define FEAT_ENHANCE_ARROW_ELEMENTAL_BURST 347
#define FEAT_ENHANCE_ARROW_ALIGNED 348
#define FEAT_ENHANCE_ARROW_DISTANCE 349
#define FEAT_INTENSIFY_SPELL 350
#define FEAT_SNEAK_ATTACK_OF_OPPORTUNITY 351
#define FEAT_STEADFAST_DETERMINATION 352
#define FEAT_BACKSTAB 353
#define FEAT_SELF_CONCEALMENT 354
#define FEAT_SWARM_OF_ARROWS 355
#define FEAT_EPIC_PROWESS 356
#define FEAT_PARRY 357
#define FEAT_RIPOSTE 358
#define FEAT_NO_RETREAT 359
#define FEAT_CRIPPLING_CRITICAL 360
#define FEAT_DRAGON_MOUNT_BOOST 361
#define FEAT_DRAGON_MOUNT_BREATH 362
#define FEAT_SACRED_FLAMES 363 /* sacred fist */
#define FEAT_FINANCIAL_EXPERT 364
#define FEAT_THEORY_TO_PRACTICE 365
#define FEAT_RUTHLESS_NEGOTIATOR 366
#define FEAT_CRYSTAL_FIST 367
#define FEAT_CRYSTAL_BODY 368
#define FEAT_IMPROVED_SPELL_RESISTANCE 369
#define FEAT_SHIELD_CHARGE 370
#define FEAT_SHIELD_SLAM 371
#define FEAT_SPELLBATTLE 372
#define FEAT_APPLY_POISON 373
#define FEAT_DIRT_KICK 374
#define FEAT_INDOMITABLE_RAGE 375
/* rage powers (1st batch) */
#define FEAT_RP_SURPRISE_ACCURACY 376
#define FEAT_RP_POWERFUL_BLOW 377
#define FEAT_RP_RENEWED_VIGOR 378
#define FEAT_RP_HEAVY_SHRUG 379
#define FEAT_RP_FEARLESS_RAGE 380
#define FEAT_RP_COME_AND_GET_ME 381
/* end rage powers */
#define FEAT_DUAL_WEAPON_FIGHTING 382
#define FEAT_IMPROVED_DUAL_WEAPON_FIGHTING 383
#define FEAT_GREATER_DUAL_WEAPON_FIGHTING 384
#define FEAT_PERFECT_DUAL_WEAPON_FIGHTING 385
#define FEAT_EPIC_MANYSHOT 386
#define FEAT_BLINDING_SPEED 387
#define FEAT_VANISH 388
#define FEAT_IMPROVED_VANISH 389
#define FEAT_WEAPON_PROFICIENCY_BARD 390
#define FEAT_RAGING_CRITICAL 391
#define FEAT_EATER_OF_MAGIC 392
#define FEAT_RAGE_RESISTANCE 393
#define FEAT_DEATHLESS_FRENZY 394
#define FEAT_KEEN_STRIKE 395
#define FEAT_OUTSIDER 396
#define FEAT_ARMOR_TRAINING 397
#define FEAT_WEAPON_TRAINING 398
#define FEAT_ARMOR_MASTERY 399
#define FEAT_WEAPON_MASTERY_2 400
#define FEAT_ARMOR_MASTERY_2 401
#define FEAT_STALWART_WARRIOR 402
#define FEAT_EPIC_WEAPON_SPECIALIZATION 403
#define FEAT_LIGHTNING_ARC 404
#define FEAT_ACID_DART 405
#define FEAT_FIRE_BOLT 406
#define FEAT_ICICLE 407
#define FEAT_DOMAIN_ELECTRIC_RESIST 408
#define FEAT_DOMAIN_ACID_RESIST 409
#define FEAT_DOMAIN_FIRE_RESIST 410
#define FEAT_DOMAIN_COLD_RESIST 411
#define FEAT_GLORIOUS_RIDER 412
#define FEAT_LEGENDARY_RIDER 413
#define FEAT_EPIC_MOUNT 414
#define FEAT_BANE_OF_ENEMIES 415
#define FEAT_EPIC_FAVORED_ENEMY 416
#define FEAT_QUICK_CHANT 417
#define FEAT_MUMMY_DUST 418
#define FEAT_DRAGON_KNIGHT 419
#define FEAT_GREATER_RUIN 420
#define FEAT_HELLBALL 421
#define FEAT_EPIC_MAGE_ARMOR 422
#define FEAT_EPIC_WARDING 423
#define FEAT_CHAOTIC_WEAPON 424
#define FEAT_CURSE_TOUCH 425
#define FEAT_DESTRUCTIVE_SMITE 426
#define FEAT_DESTRUCTIVE_AURA 427
#define FEAT_EVIL_TOUCH 428
#define FEAT_EVIL_SCYTHE 429
#define FEAT_GOOD_TOUCH 430
#define FEAT_GOOD_LANCE 431
#define FEAT_HEALING_TOUCH 432
#define FEAT_EMPOWERED_HEALING 433
#define FEAT_KNOWLEDGE 434
#define FEAT_EYE_OF_KNOWLEDGE 435
#define FEAT_BLESSED_TOUCH 436
#define FEAT_LAWFUL_WEAPON 437
#define FEAT_DECEPTION 438
#define FEAT_COPYCAT 439
#define FEAT_MASS_INVIS 440
#define FEAT_RESISTANCE 441
#define FEAT_SAVES 442
#define FEAT_AURA_OF_PROTECTION 443
#define FEAT_ETH_SHIFT 444
#define FEAT_BATTLE_RAGE 445
#define FEAT_WEAPON_EXPERT 446
#define FEAT_SONG_OF_DRAGONS 447
#define FEAT_STRONG_AGAINST_POISON 448
#define FEAT_STRONG_AGAINST_DISEASE 449
#define FEAT_HALF_TROLL_RACIAL_ADJUSTMENT 450
#define FEAT_SPELL_VULNERABILITY 451
#define FEAT_ENCHANTMENT_VULNERABILITY 452
#define FEAT_PHYSICAL_VULNERABILITY 453
#define FEAT_MAGICAL_HERITAGE 454
#define FEAT_ARCANA_GOLEM_RACIAL_ADJUSTMENT 455
#define FEAT_VITAL 456
#define FEAT_HARDY 457
#define FEAT_CRYSTAL_SKIN 458
#define FEAT_LAST_WORD 459
#define FEAT_LIMITLESS_SHAPES 460
#define FEAT_CRYSTAL_DWARF_RACIAL_ADJUSTMENT 461
#define FEAT_VULNERABLE_TO_COLD 462
#define FEAT_TRELUX_EXOSKELETON 463
#define FEAT_LEAP 464
#define FEAT_TRELUX_EQ 465
#define FEAT_TRELUX_PINCERS 466
#define FEAT_TRELUX_RACIAL_ADJUSTMENT 467
#define FEAT_NATURAL_ATTACK 468
#define FEAT_SHIFTER_SHAPES_1 469
#define FEAT_SHIFTER_SHAPES_2 470
#define FEAT_SHIFTER_SHAPES_3 471
#define FEAT_SHIFTER_SHAPES_4 472
#define FEAT_SHIFTER_SHAPES_5 473
/* cleric circle */
#define FEAT_CLERIC_1ST_CIRCLE 474
#define FEAT_CLERIC_2ND_CIRCLE 475
#define FEAT_CLERIC_3RD_CIRCLE 476
#define FEAT_CLERIC_4TH_CIRCLE 477
#define FEAT_CLERIC_5TH_CIRCLE 478
#define FEAT_CLERIC_6TH_CIRCLE 479
#define FEAT_CLERIC_7TH_CIRCLE 480
#define FEAT_CLERIC_8TH_CIRCLE 481
#define FEAT_CLERIC_9TH_CIRCLE 482
#define FEAT_CLERIC_EPIC_SPELL 483
/* wizard circle */
#define FEAT_WIZARD_1ST_CIRCLE 484
#define FEAT_WIZARD_2ND_CIRCLE 485
#define FEAT_WIZARD_3RD_CIRCLE 486
#define FEAT_WIZARD_4TH_CIRCLE 487
#define FEAT_WIZARD_5TH_CIRCLE 488
#define FEAT_WIZARD_6TH_CIRCLE 489
#define FEAT_WIZARD_7TH_CIRCLE 490
#define FEAT_WIZARD_8TH_CIRCLE 491
#define FEAT_WIZARD_9TH_CIRCLE 492
#define FEAT_WIZARD_EPIC_SPELL 493
/**/
#define FEAT_WEAPON_PROFICIENCY_DROW 494 // drow
#define FEAT_DROW_RACIAL_ADJUSTMENT 495  // drow
#define FEAT_DROW_SPELL_RESISTANCE 496   // drow
#define FEAT_SLA_FAERIE_FIRE 497         // drow, spell-like ability
#define FEAT_SLA_LEVITATE 498            // drow, spell-like ability
#define FEAT_SLA_DARKNESS 499            // drow, spell-like ability
#define FEAT_LIGHT_BLINDNESS 500         // underdark/underworld racial disadvantage
/* druid circle */
#define FEAT_DRUID_1ST_CIRCLE 501
#define FEAT_DRUID_2ND_CIRCLE 502
#define FEAT_DRUID_3RD_CIRCLE 503
#define FEAT_DRUID_4TH_CIRCLE 504
#define FEAT_DRUID_5TH_CIRCLE 505
#define FEAT_DRUID_6TH_CIRCLE 506
#define FEAT_DRUID_7TH_CIRCLE 507
#define FEAT_DRUID_8TH_CIRCLE 508
#define FEAT_DRUID_9TH_CIRCLE 509
#define FEAT_DRUID_EPIC_SPELL 510
/* sorcerer circle */
#define FEAT_SORCERER_1ST_CIRCLE 511
#define FEAT_SORCERER_2ND_CIRCLE 512
#define FEAT_SORCERER_3RD_CIRCLE 513
#define FEAT_SORCERER_4TH_CIRCLE 514
#define FEAT_SORCERER_5TH_CIRCLE 515
#define FEAT_SORCERER_6TH_CIRCLE 516
#define FEAT_SORCERER_7TH_CIRCLE 517
#define FEAT_SORCERER_8TH_CIRCLE 518
#define FEAT_SORCERER_9TH_CIRCLE 519
#define FEAT_SORCERER_EPIC_SPELL 520
/* paladin circle */
#define FEAT_PALADIN_1ST_CIRCLE 521
#define FEAT_PALADIN_2ND_CIRCLE 522
#define FEAT_PALADIN_3RD_CIRCLE 523
#define FEAT_PALADIN_4TH_CIRCLE 524
/* ranger circle */
#define FEAT_RANGER_1ST_CIRCLE 525
#define FEAT_RANGER_2ND_CIRCLE 526
#define FEAT_RANGER_3RD_CIRCLE 527
#define FEAT_RANGER_4TH_CIRCLE 528
/* bard circle */
#define FEAT_BARD_1ST_CIRCLE 529
#define FEAT_BARD_2ND_CIRCLE 530
#define FEAT_BARD_3RD_CIRCLE 531
#define FEAT_BARD_4TH_CIRCLE 532
#define FEAT_BARD_5TH_CIRCLE 533
#define FEAT_BARD_6TH_CIRCLE 534
#define FEAT_BARD_EPIC_SPELL 535
/* cleric slots [MUST BE KEPT TOGETHER] */
#define FEAT_CLERIC_1ST_CIRCLE_SLOT 536
#define CLR_SLT_0 (FEAT_CLERIC_1ST_CIRCLE_SLOT - 1)
#define FEAT_CLERIC_2ND_CIRCLE_SLOT 537
#define FEAT_CLERIC_3RD_CIRCLE_SLOT 538
#define FEAT_CLERIC_4TH_CIRCLE_SLOT 539
#define FEAT_CLERIC_5TH_CIRCLE_SLOT 540
#define FEAT_CLERIC_6TH_CIRCLE_SLOT 541
#define FEAT_CLERIC_7TH_CIRCLE_SLOT 542
#define FEAT_CLERIC_8TH_CIRCLE_SLOT 543
#define FEAT_CLERIC_9TH_CIRCLE_SLOT 544
#define FEAT_CLERIC_EPIC_SPELL_SLOT 545
/* wizard slots [MUST BE KEPT TOGETHER] */
/*marker for slot-assignment, must match 1st slot */
#define FEAT_WIZARD_1ST_CIRCLE_SLOT 546
#define WIZ_SLT_0 (FEAT_WIZARD_1ST_CIRCLE_SLOT - 1)
#define FEAT_WIZARD_2ND_CIRCLE_SLOT 547
#define FEAT_WIZARD_3RD_CIRCLE_SLOT 548
#define FEAT_WIZARD_4TH_CIRCLE_SLOT 549
#define FEAT_WIZARD_5TH_CIRCLE_SLOT 550
#define FEAT_WIZARD_6TH_CIRCLE_SLOT 551
#define FEAT_WIZARD_7TH_CIRCLE_SLOT 552
#define FEAT_WIZARD_8TH_CIRCLE_SLOT 553
#define FEAT_WIZARD_9TH_CIRCLE_SLOT 554
#define FEAT_WIZARD_EPIC_SPELL_SLOT 555
/* druid slots [MUST BE KEPT TOGETHER] */
#define FEAT_DRUID_1ST_CIRCLE_SLOT 556
#define DRD_SLT_0 (FEAT_DRUID_1ST_CIRCLE_SLOT - 1)
#define FEAT_DRUID_2ND_CIRCLE_SLOT 557
#define FEAT_DRUID_3RD_CIRCLE_SLOT 558
#define FEAT_DRUID_4TH_CIRCLE_SLOT 559
#define FEAT_DRUID_5TH_CIRCLE_SLOT 560
#define FEAT_DRUID_6TH_CIRCLE_SLOT 561
#define FEAT_DRUID_7TH_CIRCLE_SLOT 562
#define FEAT_DRUID_8TH_CIRCLE_SLOT 563
#define FEAT_DRUID_9TH_CIRCLE_SLOT 564
#define FEAT_DRUID_EPIC_SPELL_SLOT 565
/* sorcerer slots [MUST BE KEPT TOGETHER] */
#define FEAT_SORCERER_1ST_CIRCLE_SLOT 566
#define SRC_SLT_0 (FEAT_SORCERER_1ST_CIRCLE_SLOT - 1)
#define FEAT_SORCERER_2ND_CIRCLE_SLOT 567
#define FEAT_SORCERER_3RD_CIRCLE_SLOT 568
#define FEAT_SORCERER_4TH_CIRCLE_SLOT 569
#define FEAT_SORCERER_5TH_CIRCLE_SLOT 570
#define FEAT_SORCERER_6TH_CIRCLE_SLOT 571
#define FEAT_SORCERER_7TH_CIRCLE_SLOT 572
#define FEAT_SORCERER_8TH_CIRCLE_SLOT 573
#define FEAT_SORCERER_9TH_CIRCLE_SLOT 574
#define FEAT_SORCERER_EPIC_SPELL_SLOT 575
/* paladin slots [MUST BE KEPT TOGETHER] */
#define FEAT_PALADIN_1ST_CIRCLE_SLOT 576
#define PLD_SLT_0 (FEAT_PALADIN_1ST_CIRCLE_SLOT - 1)
#define FEAT_PALADIN_2ND_CIRCLE_SLOT 577
#define FEAT_PALADIN_3RD_CIRCLE_SLOT 578
#define FEAT_PALADIN_4TH_CIRCLE_SLOT 579
/* ranger slots [MUST BE KEPT TOGETHER] */
#define FEAT_RANGER_1ST_CIRCLE_SLOT 580
#define RNG_SLT_0 (FEAT_RANGER_1ST_CIRCLE_SLOT - 1)
#define FEAT_RANGER_2ND_CIRCLE_SLOT 581
#define FEAT_RANGER_3RD_CIRCLE_SLOT 582
#define FEAT_RANGER_4TH_CIRCLE_SLOT 583
/* bard slots [MUST BE KEPT TOGETHER] */
#define FEAT_BARD_1ST_CIRCLE_SLOT 584
#define BRD_SLT_0 (FEAT_BARD_1ST_CIRCLE_SLOT - 1)
#define FEAT_BARD_2ND_CIRCLE_SLOT 585
#define FEAT_BARD_3RD_CIRCLE_SLOT 586
#define FEAT_BARD_4TH_CIRCLE_SLOT 587
#define FEAT_BARD_5TH_CIRCLE_SLOT 588
#define FEAT_BARD_6TH_CIRCLE_SLOT 589
#define FEAT_BARD_EPIC_SPELL_SLOT 590
/* sorcerer bloodlines (1st batch) */
#define FEAT_SORCERER_BLOODLINE_DRACONIC 591
#define FEAT_DRACONIC_HERITAGE_CLAWS 592
#define FEAT_DRACONIC_HERITAGE_DRAGON_RESISTANCES 593
#define FEAT_DRACONIC_HERITAGE_BREATHWEAPON 594
#define FEAT_DRACONIC_HERITAGE_WINGS 595
#define FEAT_DRACONIC_HERITAGE_POWER_OF_WYRMS 596
#define FEAT_DRACONIC_BLOODLINE_ARCANA 597
#define FEAT_SORCERER_BLOODLINE_ARCANE 598
#define FEAT_ARCANE_BLOODLINE_ARCANA 599
#define FEAT_METAMAGIC_ADEPT 600
#define FEAT_NEW_ARCANA 601
#define FEAT_SCHOOL_POWER 602
#define FEAT_ARCANE_APOTHEOSIS 603
/* Mystic theurge */
#define FEAT_THEURGE_SPELLCASTING 604
/* Alchemist */
#define FEAT_CONCOCT_LVL_1 605
#define ALC_SLT_0 (FEAT_CONCOCT_LVL_1 - 1)
#define FEAT_CONCOCT_LVL_2 606
#define FEAT_CONCOCT_LVL_3 607
#define FEAT_CONCOCT_LVL_4 608
#define FEAT_CONCOCT_LVL_5 609
#define FEAT_CONCOCT_LVL_6 610
#define FEAT_MUTAGEN 611
#define FEAT_BOMBS 612
#define FEAT_ALCHEMICAL_DISCOVERY 613
#define FEAT_SWIFT_POISONING 614
#define FEAT_SWIFT_ALCHEMY 615
#define FEAT_POISON_IMMUNITY 616
#define FEAT_PERSISTENT_MUTAGEN 617
#define FEAT_INSTANT_ALCHEMY 618
#define FEAT_GRAND_ALCHEMICAL_DISCOVERY 619
#define FEAT_PSYCHOKINETIC 620
#define FEAT_CURING_TOUCH 621
#define FEAT_LUCK_OF_HEROES 622
/* arcane shadow (trickster) */
#define FEAT_IMPROMPTU_SNEAK_ATTACK 623
#define FEAT_INVISIBLE_ROGUE 624
#define FEAT_MAGICAL_AMBUSH 625
#define FEAT_SURPRISE_SPELLS 626
/* end arcane shadow */
#define FEAT_WIS_AC_BONUS 627
#define FEAT_LVL_AC_BONUS 628
#define FEAT_INNER_FIRE 629              /* sacred fist */
#define FEAT_INNER_FLAME FEAT_INNER_FIRE /* sacred fist */
// more alchemist
#define FEAT_BOMB_MASTERY 630
// end more alchemist
#define FEAT_EFFICIENT_PERFORMANCE 631
#define FEAT_TRUE_SIGHT 632
#define FEAT_PARALYSIS_IMMUNITY 633
#define FEAT_IRON_GOLEM_IMMUNITY 634
#define FEAT_POISON_BREATH 635
#define FEAT_TAIL_SPIKES 636
#define FEAT_PIXIE_DUST 637
#define FEAT_PIXIE_INVISIBILITY 638
#define FEAT_EFREETI_MAGIC 639
#define FEAT_DRAGON_MAGIC 640
#define FEAT_EPIC_WILDSHAPE 641
#define FEAT_EPIC_SPELL_FOCUS 642
/* duergar */
#define FEAT_STRONG_SPELL_HARDINESS 643
#define FEAT_DUERGAR_RACIAL_ADJUSTMENT 644
#define FEAT_AFFINITY_MOVE_SILENT 645
#define FEAT_AFFINITY_LISTEN 646
#define FEAT_AFFINITY_SPOT 647
#define FEAT_SLA_INVIS 648
#define FEAT_SLA_STRENGTH 649
#define FEAT_SLA_ENLARGE 650
#define FEAT_PHANTASM_RESIST 651
#define FEAT_PARALYSIS_RESIST 652
#define FEAT_SPELL_CRITICAL 653
#define FEAT_DIVERSE_TRAINING 654
#define FEAT_SORCERER_BLOODLINE_FEY 655
#define FEAT_FEY_BLOODLINE_ARCANA 656
#define FEAT_LAUGHING_TOUCH 657
#define FEAT_FLEETING_GLANCE 658
#define FEAT_FEY_MAGIC 659
#define FEAT_SOUL_OF_THE_FEY 660
#define FEAT_SORCERER_BLOODLINE_UNDEAD 661
#define FEAT_UNDEAD_BLOODLINE_ARCANA 662
#define FEAT_GRAVE_TOUCH 663
#define FEAT_DEATHS_GIFT 664
#define FEAT_GRASP_OF_THE_DEAD 665
#define FEAT_INCORPOREAL_FORM 666
#define FEAT_ONE_OF_US 667
#define FEAT_EPIC_SPELL_PENETRATION 668
#define FEAT_BOON_COMPANION 669
#define FEAT_IGNORE_SPELL_FAILURE 670
#define FEAT_CHANNEL_SPELL 671
#define FEAT_MULTIPLE_CHANNEL_SPELL 672
#define FEAT_WEAPON_PROFICIENCY_PSIONICIST 673
#define FEAT_PSIONICIST_1ST_CIRCLE 674
#define FEAT_PSIONICIST_2ND_CIRCLE 675
#define FEAT_PSIONICIST_3RD_CIRCLE 676
#define FEAT_PSIONICIST_4TH_CIRCLE 677
#define FEAT_PSIONICIST_5TH_CIRCLE 678
#define FEAT_PSIONICIST_6TH_CIRCLE 679
#define FEAT_PSIONICIST_7TH_CIRCLE 680
#define FEAT_PSIONICIST_8TH_CIRCLE 681
#define FEAT_PSIONICIST_9TH_CIRCLE 682
#define FEAT_ALIGNED_ATTACK_GOOD 683
#define FEAT_ALIGNED_ATTACK_EVIL 684
#define FEAT_ALIGNED_ATTACK_CHAOS 685
#define FEAT_ALIGNED_ATTACK_LAW 686
#define FEAT_COMBAT_MANIFESTATION 687
#define FEAT_CRITICAL_FOCUS 688
#define FEAT_ELEMENTAL_FOCUS_FIRE 689
#define FEAT_ELEMENTAL_FOCUS_ACID 690
#define FEAT_ELEMENTAL_FOCUS_SOUND 691
#define FEAT_ELEMENTAL_FOCUS_ELECTRICITY 692
#define FEAT_ELEMENTAL_FOCUS_COLD 693
#define FEAT_POWER_PENETRATION 694
#define FEAT_GREATER_POWER_PENETRATION 695
#define FEAT_QUICK_MIND 696
#define FEAT_PSIONIC_RECOVERY 697
#define FEAT_PROFICIENT_PSIONICIST 698
#define FEAT_ENHANCED_POWER_DAMAGE 699
#define FEAT_EXPANDED_KNOWLEDGE 700
#define FEAT_PSIONIC_ENDOWMENT 701
#define FEAT_PSIONIC_FOCUS 702
#define FEAT_EMPOWERED_PSIONICS 703
#define FEAT_MIGHTY_POWER_PENETRATION 704
#define FEAT_BREACH_POWER_RESISTANCE 705
#define FEAT_DOUBLE_MANIFEST 706
#define FEAT_PERPETUAL_FORESIGHT 707
#define FEAT_PROFICIENT_AUGMENTING 708
#define FEAT_EXPERT_AUGMENTING 709
#define FEAT_MASTER_AUGMENTING 710
#define FEAT_SHADOW_ILLUSION 711
#define FEAT_SUMMON_SHADOW 712
#define FEAT_SHADOW_CALL 713
#define FEAT_SHADOW_JUMP 714
#define FEAT_SHADOW_POWER 715
#define FEAT_SHADOW_MASTER 716
#define FEAT_WEAPON_PROFICIENCY_SHADOWDANCER 717
#define FEAT_AURA_OF_RESOLVE 718
#define FEAT_AURA_OF_JUSTICE 719
#define FEAT_AURA_OF_FAITH 720
#define FEAT_AURA_OF_RIGHTEOUSNESS 721
#define FEAT_HOLY_CHAMPION 722
#define FEAT_TOUCH_OF_CORRUPTION 723
#define FEAT_UNHOLY_RESILIENCE 724
#define FEAT_AURA_OF_COWARDICE 725
#define FEAT_CRUELTY 726
#define FEAT_PLAGUE_BRINGER 727
#define FEAT_COMMAND_UNDEAD 728
#define FEAT_FIENDISH_BOON 729
#define FEAT_AURA_OF_DESPAIR 730
#define FEAT_AURA_OF_VENGEANCE 731
#define FEAT_AURA_OF_SIN 732
#define FEAT_AURA_OF_DEPRAVITY 733
#define FEAT_UNHOLY_CHAMPION 734
#define FEAT_BLACKGUARD_1ST_CIRCLE 735
#define FEAT_BLACKGUARD_2ND_CIRCLE 736
#define FEAT_BLACKGUARD_3RD_CIRCLE 737
#define FEAT_BLACKGUARD_4TH_CIRCLE 738
#define FEAT_BLACKGUARD_1ST_CIRCLE_SLOT 739
#define FEAT_BLACKGUARD_2ND_CIRCLE_SLOT 740
#define FEAT_BLACKGUARD_3RD_CIRCLE_SLOT 741
#define FEAT_BLACKGUARD_4TH_CIRCLE_SLOT 742
#define BKG_SLT_0 (FEAT_BLACKGUARD_1ST_CIRCLE_SLOT - 1)
#define FEAT_CHANNEL_ENERGY 743
#define FEAT_HOLY_WARRIOR 744
#define FEAT_UNHOLY_WARRIOR 745
#define FEAT_QUIET_DEATH 797
#define FEAT_SWIFT_DEATH 798
#define FEAT_ANGEL_OF_DEATH 799
#define FEAT_WEAPON_PROFICIENCY_ASSASSIN 800
#define FEAT_HIDDEN_WEAPONS 801
#define FEAT_TRUE_DEATH 802
/*lich*/
#define FEAT_LICH_RACIAL_ADJUSTMENT 803 // lich
#define FEAT_LICH_SPELL_RESIST 804      // lich
#define FEAT_LICH_DAM_RESIST 805        // lich
#define FEAT_LICH_TOUCH 806             // lich
#define FEAT_LICH_REJUV 807             // lich
#define FEAT_LICH_FEAR 808              // lich
/******/
#define FEAT_ELECTRIC_IMMUNITY 809
#define FEAT_COLD_IMMUNITY 810

// inquisitor
#define FEAT_INQUISITOR_WEAPON_PROFICIENCY 811
/* inquisitor circle */
#define FEAT_INQUISITOR_1ST_CIRCLE 812
#define FEAT_INQUISITOR_2ND_CIRCLE 813
#define FEAT_INQUISITOR_3RD_CIRCLE 814
#define FEAT_INQUISITOR_4TH_CIRCLE 815
#define FEAT_INQUISITOR_5TH_CIRCLE 816
#define FEAT_INQUISITOR_6TH_CIRCLE 817
#define FEAT_INQUISITOR_EPIC_SPELL 818
/* INQUISITOR slots [MUST BE KEPT TOGETHER] */
#define FEAT_INQUISITOR_1ST_CIRCLE_SLOT 819
#define INQ_SLT_0 (FEAT_INQUISITOR_1ST_CIRCLE_SLOT - 1)
#define FEAT_INQUISITOR_2ND_CIRCLE_SLOT 820
#define FEAT_INQUISITOR_3RD_CIRCLE_SLOT 821
#define FEAT_INQUISITOR_4TH_CIRCLE_SLOT 822
#define FEAT_INQUISITOR_5TH_CIRCLE_SLOT 823
#define FEAT_INQUISITOR_6TH_CIRCLE_SLOT 824
#define FEAT_JUDGEMENT 825
#define FEAT_MONSTER_LORE 826
#define FEAT_STERN_GAZE 827
#define FEAT_CUNNING_INITIATIVE 828
#define FEAT_DETECT_ALIGNMENT 829
#define FEAT_SOLO_TACTICS 830
#define FEAT_TEAMWORK 831
#define FEAT_BANE 832
#define FEAT_STALWART 833
#define FEAT_GREATER_BANE 834
#define FEAT_EXPLOIT_WEAKNESS 835
#define FEAT_SLAYER 836
#define FEAT_TRUE_JUDGEMENT 837
#define FEAT_SECOND_JUDGEMENT 838
#define FEAT_THIRD_JUDGEMENT 839
#define FEAT_FOURTH_JUDGEMENT 840
#define FEAT_FIFTH_JUDGEMENT 841
#define FEAT_PERFECT_JUDGEMENT 842
#define FEAT_BACK_TO_BACK 843
#define FEAT_COORDINATED_DEFENSE 844
#define FEAT_COORDINATED_MANEUVERS 845
#define FEAT_COORDINATED_SHOT 846
#define FEAT_DUCK_AND_COVER 847
#define FEAT_HARDER_THEY_FALL 848
#define FEAT_OUTFLANK 849
#define FEAT_PAIRED_OPPORTUNISTS 850
#define FEAT_PRECISE_FLANKING 851
#define FEAT_PHALANX_FIGHTER 852
#define FEAT_SEIZE_THE_MOMENT 853
#define FEAT_SHAKE_IT_OFF 854
#define FEAT_SHIELD_WALL 855
#define FEAT_SHIELDED_CASTER 856
#define FEAT_STEALTH_SYNERGY 857
#define FEAT_TANDEM_TRIP 858
#define FEAT_TARGETTED_OPPORTUNITY 859
/* wizard bonus feats */
#define FEAT_WIZ_MEMORIZATION 860
#define FEAT_WIZ_CHANT 861
#define FEAT_WIZ_DEBUFF 862
/* END wizard bonus feats */
/* Vampire Racial Feats */
#define FEAT_VAMPIRE_NATURAL_ARMOR 863
#define FEAT_VAMPIRE_DAMAGE_REDUCTION 864
#define FEAT_VAMPIRE_ENERGY_RESISTANCE 865
#define FEAT_VAMPIRE_FAST_HEALING 866
#define FEAT_VAMPIRE_WEAKNESSES 867
#define FEAT_VAMPIRE_BLOOD_DRAIN 868
#define FEAT_VAMPIRE_CHILDREN_OF_THE_NIGHT 869
#define FEAT_VAMPIRE_CREATE_SPAWN 870
#define FEAT_VAMPIRE_DOMINATE 871
#define FEAT_VAMPIRE_ENERGY_DRAIN 872
#define FEAT_VAMPIRE_CHANGE_SHAPE 873
#define FEAT_VAMPIRE_GASEOUS_FORM 874
#define FEAT_VAMPIRE_SPIDER_CLIMB 875
#define FEAT_VAMPIRE_SKILL_BONUSES 876
#define FEAT_VAMPIRE_ABILITY_SCORE_BOOSTS 877
#define FEAT_VAMPIRE_BONUS_FEATS 878
/* END vampire racial feats */
/* some new epic psi feats */
#define FEAT_EPIC_SHAMBLER 879
#define FEAT_EPIC_POWER_PENETRATION 880
#define FEAT_EPIC_POWER_DAMAGE 881
#define FEAT_EPIC_PSI_MIND 882
#define FEAT_EPIC_AUGMENTING 883
#define FEAT_EPIC_PSIONICS 884
#define FEAT_MASTER_OF_THE_MIND 885
#define FEAT_PSI_POWER_IMPALE_MIND 886
#define FEAT_PSI_POWER_RAZOR_STORM 887
#define FEAT_PSI_POWER_PSYCHOKINETIC_THRASHING 888
#define FEAT_PSI_POWER_EPIC_PSIONIC_WARD 889
/*** end new psi epic feats ***/
/* moar feats! */
#define FEAT_INSECTBEING 890
#define FEAT_EPIC_SHIELD_USER 891
// new racial feats
// wood/wild elf
#define FEAT_WOOD_ELF_RACIAL_ADJUSTMENT 892
#define FEAT_WOOD_ELF_FLEETNESS 893
#define FEAT_WOOD_ELF_MASK_OF_THE_WILD 894
// moon / regular elves
#define FEAT_MOON_ELF_RACIAL_ADJUSTMENT 895
#define FEAT_MOON_ELF_BATHED_IN_MOONLIGHT 896
#define FEAT_MOON_ELF_LUNAR_MAGIC 897
// dwarf / shield dwarf
#define FEAT_SHIELD_DWARF_RACIAL_ADJUSTMENT 898
#define FEAT_SHIELD_DWARF_ARMOR_TRAINING 899
#define FEAT_DWARVEN_WEAPON_PROFICIENCY 900
#define FEAT_ENCUMBERED_RESILIENCE 901
// lightfoot / normal halfling
#define FEAT_LIGHTFOOT_HALFLING_RACIAL_ADJUSTMENT 902
#define FEAT_NATURALLY_STEALTHY 903
// gnome / rock gnome
#define FEAT_ROCK_GNOME_RACIAL_ADJUSTMENT 904
#define FEAT_ARTIFICERS_LORE 905
#define FEAT_TINKER 906
// Half Elf
#define FEAT_ADAPTABILITY 907
#define FEAT_HALF_ELF_RACIAL_ADJUSTMENT 908
// half Orc
#define FEAT_MENACING 909
#define FEAT_RELENTLESS_ENDURANCE 910
#define FEAT_SAVAGE_ATTACKS 911
// drow
#define FEAT_DROW_INNATE_MAGIC 912
// duergar
#define FEAT_DUERGAR_MAGIC 913
// half drow
#define FEAT_HALF_DROW_SPELL_RESISTANCE 914
#define FEAT_HALF_DROW_RACIAL_ADJUSTMENT 915
// dragonborn
#define FEAT_DRAGONBORN_BREATH 916
#define FEAT_DRAGONBORN_RESISTANCE 917
#define FEAT_DRAGONBORN_RACIAL_ADJUSTMENT 918
#define FEAT_DRAGONBORN_FURY 919
#define FEAT_DRAGONBORN_ANCESTRY 920
// tieflings
#define FEAT_TIEFLING_HELLISH_RESISTANCE 921
#define FEAT_TIEFLING_RACIAL_ADJUSTMENT 922
#define FEAT_TIEFLING_MAGIC 923
#define FEAT_TIEFLING_INFERNAL_LEGACY FEAT_TIEFLING_MAGIC
#define FEAT_BLOODHUNT 924
// stout halflings
#define FEAT_STOUT_HALFLING_RACIAL_ADJUSTMENT 925
#define FEAT_STOUT_RESILIENCE 926
// forst gnomes
#define FEAT_FOREST_GNOME_RACIAL_ADJUSTMENT 927
#define FEAT_SPEAK_WITH_BEASTS 928
#define FEAT_NATURAL_ILLUSIONIST 929
// gold dwarves
#define FEAT_GOLD_DWARF_RACIAL_ADJUSTMENT 930
#define FEAT_GOLD_DWARF_TOUGHNESS 931
// aasimar
#define FEAT_AASIMAR_CELESTIAL_RESISTANCE 932
#define FEAT_AASIMAR_HEALING_HANDS 933
#define FEAT_AASIMAR_LIGHT_BEARER 934
#define FEAT_AASIMAR_RACIAL_ADJUSTMENT 935
#define FEAT_CELESTIAL_RESISTANCE 936
#define FEAT_ASTRAL_MAJESTY 937
// tabaxi
#define FEAT_TABAXI_RACIAL_ADJUSTMENT 938
#define FEAT_TABAXI_CATS_CLAWS 939
#define FEAT_TABAXI_FELINE_AGILITY 940
#define FEAT_TABAXI_CATS_TALENT 941
// goliath
#define FEAT_GOLIATH_RACIAL_ADJUSTMENT 942
#define FEAT_NATURAL_ATHLETE 943
#define FEAT_STONES_ENDURANCE 944
#define FEAT_POWERFUL_BUILD 945
#define FEAT_MOUNTAIN_BORN 946
// shade
#define FEAT_SHADE_RACIAL_ADJUSTMENT 947
#define FEAT_SHADOWFELL_MIND 948
#define FEAT_ONE_WITH_SHADOW 949
#define FEAT_PRACTICED_SNEAK 950
// high elf
#define FEAT_HIGH_ELF_RACIAL_ADJUSTMENT 951
#define FEAT_HIGH_ELF_CANTRIP 952
#define FEAT_HIGH_ELF_LINGUIST 953
// fae
#define FEAT_FAE_RACIAL_ADJUSTMENT 954
#define FEAT_FAE_FLIGHT 955
#define FEAT_FAE_SENSES 956
#define FEAT_FAE_MAGIC 957
#define FEAT_FAE_RESISTANCE 958
//misc
#define FEAT_DEADLY_AIM 959
// warlock
#define FEAT_ELDRITCH_BLAST 960
#define FEAT_INVOCATIONS_LEAST 961
#define FEAT_INVOCATIONS_LESSER 962
#define FEAT_INVOCATIONS_GREATER 963
#define FEAT_INVOCATIONS_DARK 964
#define FEAT_ELDRITCH_LORE 965
#define FEAT_WARLOCK_DR 966
#define FEAT_WARLOCK_DECEIVE_ITEM 967
#define FEAT_WARLOCK_FIENDISH_RESILIENCE 968
#define FEAT_EPIC_ELDRITCH_MASTER 969
#define FEAT_EPIC_ELDRITCH_BLAST 970
//more misc
#define FEAT_OVERSIZED_TWO_WEAPON_FIGHTING 971
#define FEAT_DAZZLING_DISPLAY 972
#define FEAT_VITAL_STRIKE 973
#define FEAT_IMPROVED_VITAL_STRIKE 974
#define FEAT_GREATER_VITAL_STRIKE 975
#define FEAT_ARCANE_ARMOR_TRAINING 976
#define FEAT_ARCANE_ARMOR_MASTERY 977
#define FEAT_BATTLE_CASTER 978
#define FEAT_STAGGERING_CRITICAL 979
#define FEAT_STUNNING_CRITICAL 980
#define FEAT_SICKENING_CRITICAL 981
#define FEAT_IMPALING_CRITICAL 982          // unfinished
#define FEAT_IMPROVED_IMPALING_CRITICAL 983 // unfinished
#define FEAT_CENSORING_CRITICAL 984
#define FEAT_BLEEDING_CRITICAL 985
#define FEAT_CRITICAL_MASTERY 986
#define FEAT_DOUBLE_WEAPON_FOCUS 987
#define FEAT_DOUBLE_WEAPON_SPECIALIZATION 988
#define FEAT_DOUBLE_WEAPON_DEFENSE 989
#define FEAT_DOUBLE_WEAPON_CRITICAL 990
// summoner
#define FEAT_EIDOLON 991
#define FEAT_LIFE_LINK 992
#define FEAT_SUMMON_MONSTER 993
#define FEAT_BOND_SENSES 994
#define FEAT_SHIELD_ALLY 995
#define FEAT_MAKERS_CALL 996
#define FEAT_TRANSPOSITION 997
#define FEAT_ASPECT 998
#define FEAT_GREATER_SHIELD_ALLY 999
#define FEAT_LIFE_BOND 1000
#define FEAT_MERGE_FORMS 1001
#define FEAT_GREATER_ASPECT 1002
#define FEAT_GRAND_EIDOLON 1003
#define FEAT_SUMMONER_1ST_CIRCLE 1004
#define SUM_SLT_0 (FEAT_SUMMONER_1ST_CIRCLE - 1)
#define FEAT_SUMMONER_2ND_CIRCLE 1005
#define FEAT_SUMMONER_3RD_CIRCLE 1006
#define FEAT_SUMMONER_4TH_CIRCLE 1007
#define FEAT_SUMMONER_5TH_CIRCLE 1008
#define FEAT_SUMMONER_6TH_CIRCLE 1009
#define FEAT_SUMMONER_EPIC_SPELL 1010
#define FEAT_EPIC_ASPECT 1011
#define FEAT_EPIC_EIDOLON 1012
#define FEAT_IMPROVED_AUGMENT_SUMMONING 1013
#define FEAT_EPIC_AUGMENT_SUMMONING 1014
#define FEAT_KENDER_SKILL_MOD 1015
#define FEAT_KENDER_BORROWING 1016
#define FEAT_KENDER_TAUNT 1017
#define FEAT_KENDER_FEARLESSNESS 1018
#define FEAT_WEAPON_PROFICIENCY_KENDER 1019
#define FEAT_KENDER_RACIAL_ADJUSTMENT 1020
#define FEAT_KENDER_LUCK 1021
#define FEAT_MINOTAUR_RACIAL_ADJUSTMENT 1022
#define FEAT_MINOTAUR_TOUGH_HIDE 1023
#define FEAT_MINOTAUR_INTIMIDATING 1024
#define FEAT_MINOTAUR_SEAFARING 1025
#define FEAT_MINOTAUR_GORE 1026
#define FEAT_BAAZ_DEATH_THROES 1027 // not coded yet
#define FEAT_DRACONIAN_CONTROLLED_FALL 1028
#define FEAT_DRACONIC_DEVOTION 1029
#define FEAT_DRACONIAN_GALLOP 1030
#define FEAT_DRACONIAN_DISEASE_IMMUNITY 1031
#define FEAT_BAAZ_DRACONIAN_SCALES 1032
#define FEAT_DRACONIAN_BITE 1033
#define FEAT_DEATHLESS_VIGOR 1034
#define FEAT_UNDEAD_GRAFT 1035
#define FEAT_PARALYZING_TOUCH 1036
#define FEAT_WEAKENING_TOUCH 1037
#define FEAT_DEGENERATIVE_TOUCH 1038
#define FEAT_DESTRUCTIVE_TOUCH 1039
#define FEAT_DEATHLESS_TOUCH 1040
#define FEAT_TOUGH_AS_BONE 1041
#define FEAT_DEATHLESS_MASTERY 1042
#define FEAT_PALE_MASTER_WEAPONS 1043
#define FEAT_UNDEAD_COHORT 1044
#define FEAT_IMPROVED_CHANNELLING 1045
#define FEAT_ADVANCED_CHANNELLING 1046
#define FEAT_GREATER_CHANNELLING 1047
#define FEAT_IMPROVED_ELDRITCH_DAMAGE 1048
#define FEAT_ADVANCED_ELDRITCH_DAMAGE 1049
#define FEAT_GREATER_ELDRITCH_DAMAGE 1050
#define FEAT_EPIC_ELDRITCH_DAMAGE 1051
#define FEAT_IMPROVED_ELDRITCH_POWER 1052
#define FEAT_ADVANCED_ELDRITCH_POWER 1053
#define FEAT_GREATER_ELDRITCH_POWER 1054
#define FEAT_EPIC_ELDRITCH_POWER 1055
#define FEAT_ELDRITCH_MASTER 1056
#define FEAT_GOBLIN_RACIAL_ADJUSTMENT 1057
#define FEAT_FURY_OF_THE_SMALL 1058
#define FEAT_NIMBLE_ESCAPE 1059
#define FEAT_STUBBORN_MIND 1060
#define FEAT_HOBGOBLIN_RACIAL_ADJUSTMENT 1061
#define FEAT_AUTHORITATIVE 1062
#define FEAT_FORTUNE_OF_THE_MANY 1063
// Knight of the Crown
#define FEAT_STRENGTH_OF_HONOR 1064
#define FEAT_KNIGHTLY_COURAGE 1065
#define FEAT_HEROIC_INITIATIVE 1066
#define FEAT_MIGHT_OF_HONOR 1067
#define FEAT_CROWN_OF_KNIGHTHOOD 1068
#define FEAT_HONORBOUND 1069
// Knight of the Sword
#define FEAT_DEMORALIZING_STRIKE 1070
#define FEAT_SOUL_OF_KNIGHTHOOD 1071
// Knight of The Rose
#define FEAT_LEADERSHIP 1072
#define FEAT_INSPIRE_COURAGE 1073
#define FEAT_INSPIRE_GREATNESS 1074
#define FEAT_WISDOM_OF_THE_MEASURE 1075
#define FEAT_FINAL_STAND 1076
#define FEAT_KNIGHTHOODS_FLOWER 1077
// Kapak Draconians
#define FEAT_KAPAK_DEATH_THROES 1078
#define FEAT_KAPAK_DRACONIAN_SCALES 1079
#define FEAT_KAPAK_SALIVA 1080
#define FEAT_DRACONIAN_SPELL_RESISTANCE 1081
// Knight of the Thorn
#define FEAT_DIVINER 1082
#define FEAT_READ_OMENS 1083
#define FEAT_AURA_OF_TERROR 1084
#define FEAT_READ_PORTENTS 1085
#define FEAT_COSMIC_UNDERSTANDING 1086
#define FEAT_WEAPON_TOUCH 1087
// Knight of the Skull
#define FEAT_HEART_OF_TRUTH 1088
#define FEAT_FAVOR_OF_DARKNESS 1089
#define FEAT_AURA_OF_THE_VISION 1090
// Knight of the Lily
#define FEAT_DEMORALIZE 1091
#define FEAT_FIGHT_TO_THE_DEATH 1092
#define FEAT_ONE_THOUGHT 1093
// Dragon Rider
#define FEAT_DRAGON_BOND 1094
#define FEAT_DRAGON_LINK 1095
#define FEAT_RIDERS_BOND 1096
#define FEAT_DRACONIC_PROTECTION 1097
#define FEAT_ADEPT_RIDER 1098
#define FEAT_DRACONIC_RESISTANCE 1099
#define FEAT_SKILLED_RIDER 1100
#define FEAT_MASTER_RIDER 1101
#define FEAT_UNITED_WE_STAND 1102
#define FEAT_DRAGOON_POINTS 1103
#define FEAT_AURA_OF_LIGHT 1104
#define FEAT_AUTOMATIC_SILENT_SPELL 1105
#define FEAT_AUTOMATIC_STILL_SPELL 1106
#define FEAT_BG_ACOLYTE 1107
#define FEAT_BG_CHARLATAN 1108
#define FEAT_BG_CRIMINAL 1109
#define FEAT_BG_ENTERTAINER 1110
#define FEAT_BG_FOLK_HERO 1111
#define FEAT_BG_GLADIATOR 1112
#define FEAT_BG_TRADER 1113
#define FEAT_BG_HERMIT 1114
#define FEAT_BG_SQUIRE 1115
#define FEAT_BG_NOBLE 1116
#define FEAT_BG_OUTLANDER 1117
#define FEAT_BG_PIRATE 1118
#define FEAT_BG_SAGE 1119
#define FEAT_BG_SAILOR 1120
#define FEAT_BG_SOLDIER 1121
#define FEAT_BG_URCHIN 1122
#define FEAT_IMPROVED_CRUELTIES 1123
#define FEAT_ADVANCED_CRUELTIES 1124
#define FEAT_MASTER_CRUELTIES 1125
#define FEAT_EPIC_CRUELTIES 1126
#define FEAT_DEATH_OF_ENEMIES 1127
#define FEAT_BULWARK_OF_DEFENSE 1228
#define FEAT_CHAOTIC_RAGE 1229
#define FEAT_GARGANTUAN_WILD_SHAPE 1230
#define FEAT_COLOSSAL_WILD_SHAPE 1231
#define FEAT_DEAFENING_SONG 1232
#define FEAT_OVERWHELMING_CRITICAL 1233
#define FEAT_DEVASTATING_CRITICAL 1234
#define FEAT_SURVIVAL_INSTINCT 1235
#define FEAT_PITIABLE 1236
#define FEAT_COWARDLY 1237
#define FEAT_GULLY_DWARF_RACIAL_ADJUSTMENT 1238
#define FEAT_GRUBBY 1239
#define FEAT_BOZAK_DEATH_THROES 1240
#define FEAT_BOZAK_DRACONIAN_SCALES 1241
#define FEAT_BOZAK_SPELL_RESISTANCE 1242
#define FEAT_BOZAK_SPELLCASTING 1243
#define FEAT_BOZAK_LIGHTNING_DISCHARGE 1244

// artificer class abilities
#define FEAT_ELBOW_GREASE 1245
#define FEAT_JACK_OF_ALL_TRADES 1246
#define FEAT_WEIRD_SCIENCE 1247
#define FEAT_ARTIFICER_ITEM_CREATION 1248
#define FEAT_SALVAGE 1249
#define FEAT_METAMAGIC_SCIENCE 1250
#define FEAT_IMPROVED_METAMAGIC_SCIENCE 1251
#define FEAT_IMPROVED_JACK_OF_ALL_TRADES 1252
#define FEAT_EXEMPLAR 1253

#define FEAT_GNOMISH_TINKERING 1254
#define FEAT_BRILLIANCE_AND_BLUNDER 1255
#define FEAT_CONSTRUCT_WOOD_GOLEM 1256
#define FEAT_CONSTRUCT_STONE_GOLEM 1257
#define FEAT_CONSTRUCT_IRON_GOLEM 1258

#define FEAT_WOOD_GOLEM_IMMUNITY 1260
#define FEAT_STONE_GOLEM_IMMUNITY 1261

/* feats converted from Realms of Luminari skills */
#define FEAT_SHADOW 1262
#define FEAT_CALM 1263
#define FEAT_ESTABLISH_CAMP 1264
#define FEAT_GARROTE 1265
#define FEAT_ACCOMPANY 1266
#define FEAT_TAURIC_FRAME 1267

/* Duris racial innates converted to feats, see
 * docs/systems/GAME_MECHANICS_SYSTEMS.md */
#define FEAT_SUN_VULNERABILITY 1268
#define FEAT_DAYBLIND 1269
#define FEAT_MAGIC_VULNERABILITY 1270
#define FEAT_MAGICAL_REDUCTION 1271
#define FEAT_THICK_HIDE 1272
#define FEAT_SACRILEGIOUS_POWER 1273
#define FEAT_SPELL_ABSORB 1274
#define FEAT_EYELESS 1275
#define FEAT_QUICK_THINKING 1276
#define FEAT_GROUNDFIGHTING 1277
#define FEAT_QUADRUPED_BODY 1278
#define FEAT_WATER_BREATHING 1279
#define FEAT_UNDEAD_FEALTY 1280
#define FEAT_AXE_MASTERY 1281
#define FEAT_HAMMER_MASTERY 1282
#define FEAT_LONGSWORD_MASTERY 1283
#define FEAT_GREATSWORD_MASTERY 1284
#define FEAT_HATRED 1285
#define FEAT_BATTLE_FRENZY 1286
#define FEAT_WARCALLERS_FURY 1287
#define FEAT_RRAKKMA 1288
#define FEAT_OUTDOOR_STEALTH 1289
#define FEAT_SWAMP_STEALTH 1290
#define FEAT_UNDERDARK_STEALTH 1291
#define FEAT_FOREST_SIGHT 1292
#define FEAT_SEADOG 1293
#define FEAT_MINER 1294
#define FEAT_BARTER 1295
#define FEAT_CALMING 1296
#define FEAT_SLA_FARSEE 1297
#define FEAT_SLA_STONESKIN 1298
#define FEAT_SLA_LIGHTNING_BOLT 1299
#define FEAT_SLA_FIRE_SHIELD 1300
#define FEAT_SLA_FIRE_STORM 1301
#define FEAT_SLA_SHADOW_JUMP 1302
#define FEAT_SLA_PLANE_SHIFT 1303
#define FEAT_SLA_PSIONIC_BLAST 1304
#define FEAT_SLA_SCARE 1305
#define FEAT_SLA_FIREBALL 1306
#define FEAT_SLA_MASS_DISPEL 1307
#define FEAT_SLA_FROST_BREATH 1308
#define FEAT_SLA_WEB 1309
#define FEAT_BODYSLAM 1310
#define FEAT_DOORBASH 1311
#define FEAT_STAMPEDE 1312
#define FEAT_RACIAL_FLURRY 1313
#define FEAT_SUMMON_WARG 1314
#define FEAT_SUMMON_HORDE 1315
#define FEAT_FAST_CASTING 1316
#define FEAT_SLOW_CASTING 1317
#define FEAT_BULL_CHARGE 1318
#define FEAT_BLOODLUST 1319
/* Extra arms: one more full arm per rank toward arm_count(), see
 * docs/systems/GAME_MECHANICS_SYSTEMS.md */
#define FEAT_EXTRA_ARMS 1320
/* Four arms (Thri-Kreen): two more arms toward arm_count(), opening the
 * lower-arm slots (WEAR_WIELD_3 .. WEAR_WRIST_L2) */
#define FEAT_FOUR_ARMS 1321
#define FEAT_PSIONIC_RESISTANCE 1322
/* Ship damage control (vessels-ships study S7): an epic feat of 5 ranks that
 * spares the owner's hull 4 + 4 * rank percent of each blow */
#define FEAT_SHIP_DAMAGE_CONTROL 1323
/* Improved camp: camps double as a field workshop, see rol_feats.c */
#define FEAT_IMPROVED_CAMP 1324

/** reserved above feat# + 1**/
#define FEAT_LAST_FEAT 1325
/** FEAT_LAST_FEAT + 1 ***/
#define NUM_FEATS 1326
/** absolute cap **/
#define MAX_FEATS 1500
/*****/

/* Perks System Constants */
#define MAX_PERKS_PER_CLASS 50  /* Maximum number of perks per class */
#define MAX_CHAR_PERKS 200      /* Maximum perks a character can have */
#define STAGES_PER_LEVEL 4      /* Number of stages per character level */
#define PERK_POINTS_PER_LEVEL 3 /* Points awarded per level (stages 1-3) */

/* Perk Effect Types - what the perk modifies */
#define PERK_EFFECT_NONE 0
#define PERK_EFFECT_HP 1                /* Increases max HP */
#define PERK_EFFECT_SPELL_POINTS 2      /* Increases max spell points */
#define PERK_EFFECT_ABILITY_SCORE 3     /* Modifies STR/DEX/CON/INT/WIS/CHA */
#define PERK_EFFECT_SAVE 4              /* Modifies saving throws */
#define PERK_EFFECT_AC 5                /* Modifies armor class */
#define PERK_EFFECT_SKILL 6             /* Modifies skill ranks/bonuses */
#define PERK_EFFECT_WEAPON_DAMAGE 7     /* Adds damage to weapons */
#define PERK_EFFECT_WEAPON_TOHIT 8      /* Adds to-hit bonus */
#define PERK_EFFECT_SPELL_DC 9          /* Increases spell save DC */
#define PERK_EFFECT_SPELL_DAMAGE 10     /* Increases spell damage */
#define PERK_EFFECT_SPELL_DURATION 11   /* Increases spell duration */
#define PERK_EFFECT_CASTER_LEVEL 12     /* Increases effective caster level */
#define PERK_EFFECT_DAMAGE_REDUCTION 13 /* Adds damage reduction */
#define PERK_EFFECT_SPELL_RESISTANCE 14 /* Adds spell resistance */
#define PERK_EFFECT_CRITICAL_MULT 15    /* Increases critical multiplier */
#define PERK_EFFECT_CRITICAL_CHANCE 16  /* Increases critical chance */
#define PERK_EFFECT_SPECIAL 17          /* Special/unique effect requiring code */
#define PERK_EFFECT_UNARMED_DAMAGE 18   /* Adds damage to unarmed attacks */
#define NUM_PERK_EFFECT_TYPES 19

/* Perk Categories - For organizing perks into talent trees */
#define PERK_CATEGORY_UNDEFINED 0

/* Warrior (Fighter) Perk Categories */
#define PERK_CATEGORY_WEAPON_SPECIALIST 1
#define PERK_CATEGORY_DEFENDER 2
#define PERK_CATEGORY_TACTICAL_FIGHTER 3

/* Wizard Perk Categories */
#define PERK_CATEGORY_EVOKER 4
#define PERK_CATEGORY_CONTROLLER 5
#define PERK_CATEGORY_VERSATILE_CASTER 6

/* Cleric Perk Categories */
#define PERK_CATEGORY_DIVINE_HEALER 7
#define PERK_CATEGORY_BATTLE_CLERIC 8
#define PERK_CATEGORY_DOMAIN_MASTER 9

/* Rogue Perk Categories */
#define PERK_CATEGORY_ASSASSIN 10
#define PERK_CATEGORY_MASTER_THIEF 11
#define PERK_CATEGORY_SHADOW_SCOUT 12

/* Monk Perk Categories */
#define PERK_CATEGORY_IRON_BODY 13
#define PERK_CATEGORY_PERFECT_SELF 14
#define PERK_CATEGORY_WAY_OF_THE_OPEN_HAND 15
#define PERK_CATEGORY_WAY_OF_THE_SHADOW 16
#define PERK_CATEGORY_WAY_OF_THE_FOUR_ELEMENTS 17

/* Ranger Perk Categories */
#define PERK_CATEGORY_HUNTER 18
#define PERK_CATEGORY_BEAST_MASTER 19
#define PERK_CATEGORY_WILDERNESS_WARRIOR 20

/* Druid Perk Categories */
#define PERK_CATEGORY_NATURES_WARRIOR 21
#define PERK_CATEGORY_SEASONS_HERALD 22
#define PERK_CATEGORY_NATURES_PROTECTOR 23

/* Barbarian Perk Categories */
#define PERK_CATEGORY_BERSERKER 24
#define PERK_CATEGORY_TOTEM_WARRIOR 25
#define PERK_CATEGORY_PRIMAL_CHAMPION 26

/* Paladin Perk Categories */
#define PERK_CATEGORY_KNIGHT_OF_THE_CHALICE 27
#define PERK_CATEGORY_SACRED_DEFENDER 28
#define PERK_CATEGORY_DIVINE_CHAMPION 29
/* Bard Perk Categories */
#define PERK_CATEGORY_SPELLSINGER 30
#define PERK_CATEGORY_WARCHANTER 31
#define PERK_CATEGORY_SWASHBUCKLER 32

/* Alchemist Perk Categories */
#define PERK_CATEGORY_MUTAGENIST 33
#define PERK_CATEGORY_BOMB_CRAFTSMAN 34
#define PERK_CATEGORY_EXTRACT_MASTER 35

/* Psionicist Perk Categories */
#define PERK_CATEGORY_TELEPATHIC_CONTROL 36
#define PERK_CATEGORY_PSYCHOKINETIC_ARSENAL 37
#define PERK_CATEGORY_METACREATIVE_GENIUS 38
/* Blackguard Perk Categories */
#define PERK_CATEGORY_TYRANNY_AND_FEAR 39
#define PERK_CATEGORY_PROFANE_MIGHT 40
#define PERK_CATEGORY_UNHOLY_RESILIENCE 41
/* Inquisitor Perk Categories */
#define PERK_CATEGORY_JUDGMENT_SPELLCASTING 42
#define PERK_CATEGORY_HUNTERS_ARSENAL 43
#define PERK_CATEGORY_INVESTIGATION_PERCEPTION 44
#define PERK_CATEGORY_ADAPTABLE_TACTICS 45
#define NUM_PERK_CATEGORIES 46


/* Perk IDs - organized by class */
/* Base perks start at 0, will define actual IDs in perks.c */
#define PERK_UNDEFINED 0

/* ============================================================================
 * PERK ID ALLOCATION BY CLASS (100 IDs per class)
 * ============================================================================
 * Wizard:      100-199
 * Cleric:      200-299
 * Rogue:       300-399
 * Warrior:     400-499  (Fighter)
 * Monk:        500-599
 * Druid:       600-699
 * Berserker:   700-799  (Barbarian)
 * Sorcerer:    800-899
 * Paladin:     900-999
 * Ranger:      1000-1099
 * Bard:        1100-1199
 * Alchemist:   1200-1299
 * Psionicist:  1300-1399
 * Blackguard:  1400-1499
 * Inquisitor:  1500-1599
 * Summoner:    1600-1699
 * Warlock:     1700-1799
 * Artificer:   1800-1899
 * ============================================================================ */

/* ============================================================================
 * WIZARD PERKS (100-199)
 * ============================================================================ */

/* TREE 1: GENERAL WIZARD - Tier 1 Perks (100-108) */
#define PERK_WIZARD_SPELL_FOCUS_1 100
#define PERK_WIZARD_SPELL_FOCUS_2 101
#define PERK_WIZARD_SPELL_FOCUS_3 102
#define PERK_WIZARD_ARCANE_AUGMENTATION 103
#define PERK_WIZARD_EXTENDED_SPELL_1 104
#define PERK_WIZARD_EXTENDED_SPELL_2 105
#define PERK_WIZARD_POTENT_MAGIC_1 106
#define PERK_WIZARD_POTENT_MAGIC_2 107
#define PERK_WIZARD_POTENT_MAGIC_3 108

/* TREE 2: EVOKER - Tier 1 Perks (109-113) */
#define PERK_WIZARD_SPELL_POWER_1 109
#define PERK_WIZARD_ENERGY_AFFINITY_FIRE 110
#define PERK_WIZARD_ENERGY_AFFINITY_COLD 111
#define PERK_WIZARD_ENERGY_AFFINITY_LIGHTNING 112
#define PERK_WIZARD_SPELL_PENETRATION_1 113

/* TREE 2: EVOKER - Tier 2 Perks (114-119) */
#define PERK_WIZARD_SPELL_POWER_2 114
#define PERK_WIZARD_FOCUSED_ELEMENT_FIRE 115
#define PERK_WIZARD_FOCUSED_ELEMENT_COLD 116
#define PERK_WIZARD_FOCUSED_ELEMENT_LIGHTNING 117
#define PERK_WIZARD_SPELL_CRITICAL_1 118
#define PERK_WIZARD_MAXIMIZE_SPELL 119

/* TREE 2: EVOKER - Tier 3 Perks (120-124) */
#define PERK_WIZARD_SPELL_POWER_3 120
#define PERK_WIZARD_MASTER_OF_ELEMENTS 121
#define PERK_WIZARD_SPELL_CRITICAL_2 122
#define PERK_WIZARD_EMPOWER_SPELL 123
#define PERK_WIZARD_SPELL_PENETRATION_2 124

/* TREE 2: EVOKER - Tier 4 Perks (125-126) */
#define PERK_WIZARD_ARCANE_ANNIHILATION 125
#define PERK_WIZARD_OVERWHELMING_MAGIC 126

/* TREE 3: CONTROLLER - Tier 1 Perks (127-132) */
#define PERK_WIZARD_SPELL_FOCUS_ENCHANTMENT_1 127
#define PERK_WIZARD_SPELL_FOCUS_ENCHANTMENT_2 128
#define PERK_WIZARD_SPELL_FOCUS_ENCHANTMENT_3 129
#define PERK_WIZARD_SPELL_FOCUS_ENCHANTMENT_4 130
#define PERK_WIZARD_SPELL_FOCUS_ENCHANTMENT_5 131
#define PERK_WIZARD_EXTEND_SPELL 132

/* TREE 3: CONTROLLER - Tier 2 Perks (133-137) */
#define PERK_WIZARD_GREATER_SPELL_FOCUS_ENCHANTMENT_1 133
#define PERK_WIZARD_GREATER_SPELL_FOCUS_ENCHANTMENT_2 134
#define PERK_WIZARD_GREATER_SPELL_FOCUS_ENCHANTMENT_3 135
#define PERK_WIZARD_PERSISTENT_SPELL 136
#define PERK_WIZARD_SPLIT_ENCHANTMENT 137

/* TREE 3: CONTROLLER - Tier 3 Perks (138-142) */
#define PERK_WIZARD_EXTENDED_SPELL_3 138
#define PERK_WIZARD_MASTER_ENCHANTER 139
#define PERK_WIZARD_MASTER_ILLUSIONIST 140
#define PERK_WIZARD_MASTER_TRANSMUTER 141
#define PERK_WIZARD_SPELL_MASTERY 142

/* TREE 3: CONTROLLER - Tier 4 Capstones (143-144) */
#define PERK_WIZARD_ARCHMAGE_OF_CONTROL 143
#define PERK_WIZARD_IRRESISTIBLE_MAGIC 144

/* TREE 4: VERSATILE CASTER - Tier 1 Perks (145-148) */
#define PERK_WIZARD_SPELL_FOCUS_I                                                                  \
  145                                /* 2% chance per rank spell doesn't expend slot, max 5 ranks */
#define PERK_WIZARD_QUICK_CAST_I 146 /* Free quicken metamagic once per 5 min */
#define PERK_WIZARD_ARCANE_KNOWLEDGE_I 147 /* +2 spellcraft per rank, max 3 ranks */
#define PERK_WIZARD_COMBAT_CASTING_I 148   /* +2 concentration in combat per rank, max 3 */

/* TREE 4: VERSATILE CASTER - Tier 2 Perks (149-153) */
#define PERK_WIZARD_SPELL_FOCUS_II 149     /* Additional 2% chance per rank, max 3 ranks */
#define PERK_WIZARD_QUICK_CAST_II 150      /* Free quicken once per combat */
#define PERK_WIZARD_SPELL_RECALL 151       /* Restore a spell slot once per day */
#define PERK_WIZARD_METAMAGIC_MASTER_I 152 /* Randomly reduce metamagic circle increase by 1 */
#define PERK_WIZARD_DEFENSIVE_CASTING 153  /* +4 AC when casting */

/* TREE 4: VERSATILE CASTER - Tier 3 Perks (154-158) */
#define PERK_WIZARD_SPELL_FOCUS_III 154 /* Additional 2% chance per rank, max 2 ranks (total 16%) */
#define PERK_WIZARD_METAMAGIC_MASTER_II 155 /* Metamagic circle increase reduced by 1 */
#define PERK_WIZARD_ARCANE_RECOVERY 156     /* Reduce spell prep time once per day */
#define PERK_WIZARD_SPELL_SHIELD 157        /* 10 DR + 4 AC when attacked first */

/* TREE 4: VERSATILE CASTER - Tier 4 Capstones (158-159) */
#define PERK_WIZARD_ARCHMAGES_POWER 158  /* +5% free spell, -1 metamagic cost */
#define PERK_WIZARD_ARCANE_SUPREMACY 159 /* +2 spell DCs, +2 caster level, +2 spell damage */

/* ============================================================================
 * CLERIC PERKS (200-299)
 * ============================================================================ */

/* TREE 1: DIVINE HEALER - Tier 1 Perks (200-203) */
#define PERK_CLERIC_HEALING_POWER_1 200
#define PERK_CLERIC_RADIANT_SERVANT_1 201
#define PERK_CLERIC_EFFICIENT_HEALING 202
#define PERK_CLERIC_PRESERVE_LIFE 203

/* TREE 1: DIVINE HEALER - Tier 2 Perks (204-209) */
#define PERK_CLERIC_HEALING_POWER_2 204
#define PERK_CLERIC_RADIANT_SERVANT_2 205
#define PERK_CLERIC_MASS_HEALING_FOCUS 206
#define PERK_CLERIC_EMPOWERED_HEALING_1 207
#define PERK_CLERIC_CHANNEL_ENERGY_HEAL 208
#define PERK_CLERIC_HEALING_AURA_1 209

/* TREE 1: DIVINE HEALER - Tier 3 Perks (210-214) */
#define PERK_CLERIC_HEALING_POWER_3 210
#define PERK_CLERIC_EMPOWERED_HEALING_2 211
#define PERK_CLERIC_CHANNEL_ENERGY_GREATER_HEAL 212
#define PERK_CLERIC_HEALING_AURA_2 213
#define PERK_CLERIC_RESTORATIVE_TOUCH 214

/* TREE 1: DIVINE HEALER - Tier 4 Capstones (215-216) */
#define PERK_CLERIC_DIVINE_RADIANCE 215
#define PERK_CLERIC_BEACON_OF_HOPE 216

/* TREE 2: BATTLE CLERIC - Tier 1 Perks (217-221) */
#define PERK_CLERIC_DIVINE_FAVOR_1 217
#define PERK_CLERIC_HOLY_WEAPON_1 218
#define PERK_CLERIC_ARMOR_OF_FAITH_1 219
#define PERK_CLERIC_BATTLE_BLESSING 220
#define PERK_CLERIC_SMITE_EVIL_1 221

/* TREE 2: BATTLE CLERIC - Tier 2 Perks (222-228) */
#define PERK_CLERIC_DIVINE_FAVOR_2 222
#define PERK_CLERIC_HOLY_WEAPON_2 223
#define PERK_CLERIC_ARMOR_OF_FAITH_2 224
#define PERK_CLERIC_SMITE_EVIL_2 225
#define PERK_CLERIC_DIVINE_POWER 226
#define PERK_CLERIC_CHANNEL_ENERGY_HARM 227
#define PERK_CLERIC_SPIRITUAL_WEAPON 228

/* TREE 2: BATTLE CLERIC - Tier 3 Perks (229-234) */
#define PERK_CLERIC_DIVINE_FAVOR_3 229
#define PERK_CLERIC_HOLY_WEAPON_3 230
#define PERK_CLERIC_ARMOR_OF_FAITH_3 231
#define PERK_CLERIC_SMITE_EVIL_3 232
#define PERK_CLERIC_CHANNEL_ENERGY_GREATER_HARM 233
#define PERK_CLERIC_RIGHTEOUS_FURY 234

/* TREE 2: BATTLE CLERIC - Tier 4 Capstones (235-236) */
#define PERK_CLERIC_AVATAR_OF_WAR 235
#define PERK_CLERIC_DIVINE_WRATH 236

/* TREE 3: DOMAIN MASTER - Tier 1 Perks (237-240) */
#define PERK_CLERIC_DOMAIN_FOCUS_1 237
#define PERK_CLERIC_DIVINE_SPELL_POWER_1 238
#define PERK_CLERIC_SPELL_POINT_RESERVE_1 239
#define PERK_CLERIC_TURN_UNDEAD_ENHANCEMENT_1 240

/* TREE 3: DOMAIN MASTER - Tier 2 Perks (241-247) */
#define PERK_CLERIC_DOMAIN_FOCUS_2 241
#define PERK_CLERIC_DIVINE_SPELL_POWER_2 242
#define PERK_CLERIC_SPELL_POINT_RESERVE_2 243
#define PERK_CLERIC_TURN_UNDEAD_ENHANCEMENT_2 244
#define PERK_CLERIC_EXTENDED_DOMAIN 245
#define PERK_CLERIC_DIVINE_METAMAGIC_1 246
#define PERK_CLERIC_DESTROY_UNDEAD 247

/* TREE 3: DOMAIN MASTER - Tier 3 Perks (248-253) */
#define PERK_CLERIC_DOMAIN_FOCUS_3 248
#define PERK_CLERIC_DIVINE_SPELL_POWER_3 249
#define PERK_CLERIC_SPELL_POINT_RESERVE_3 250
#define PERK_CLERIC_DIVINE_METAMAGIC_2 251
#define PERK_CLERIC_GREATER_TURNING 252
#define PERK_CLERIC_DOMAIN_MASTERY 253

/* TREE 3: DOMAIN MASTER - Tier 4 Capstones (254-255) */
#define PERK_CLERIC_DIVINE_CHANNELER 254
#define PERK_CLERIC_MASTER_OF_UNDEAD 255

/* Legacy cleric perks - deprecated aliases */
#define PERK_CLERIC_HEALING_AMP 200 /* Now PERK_CLERIC_HEALING_POWER_1 */
#define PERK_CLERIC_TOUGHNESS 205   /* Was Battle Cleric tree, now Radiant Servant 2 */

/* ============================================================================
 * ROGUE PERKS (300-399)
 * ============================================================================ */

/* TREE 1: ASSASSIN - Tier 1 Perks (300-303) */
#define PERK_ROGUE_SNEAK_ATTACK_1 300
#define PERK_ROGUE_VITAL_STRIKE 301
#define PERK_ROGUE_DEADLY_AIM_1 302
#define PERK_ROGUE_OPPORTUNIST_1 303

/* TREE 1: ASSASSIN - Tier 2 Perks (304-309) */
#define PERK_ROGUE_SNEAK_ATTACK_2 304
#define PERK_ROGUE_IMPROVED_VITAL_STRIKE 305
#define PERK_ROGUE_ASSASSINATE_1 306
#define PERK_ROGUE_DEADLY_AIM_2 307
#define PERK_ROGUE_CRIPPLING_STRIKE 308
#define PERK_ROGUE_BLEEDING_ATTACK 309

/* TREE 1: ASSASSIN - Tier 3 Perks (310-314) */
#define PERK_ROGUE_SNEAK_ATTACK_3 310
#define PERK_ROGUE_ASSASSINATE_2 311
#define PERK_ROGUE_CRITICAL_PRECISION 312
#define PERK_ROGUE_OPPORTUNIST_2 313
#define PERK_ROGUE_DEATH_ATTACK 314

/* TREE 1: ASSASSIN - Tier 4 Perks (315-316) */
#define PERK_ROGUE_MASTER_ASSASSIN 315
#define PERK_ROGUE_PERFECT_KILL 316

/* TREE 2: MASTER THIEF - Tier 1 Perks (317-320) */
#define PERK_ROGUE_SKILL_MASTERY_1 317
#define PERK_ROGUE_TRAPFINDING_EXPERT_1 318
#define PERK_ROGUE_FAST_HANDS_1 319
#define PERK_ROGUE_EVASION_TRAINING 320

/* TREE 2: MASTER THIEF - Tier 2 Perks (321-326) */
#define PERK_ROGUE_SKILL_MASTERY_2 321
#define PERK_ROGUE_TRAPFINDING_EXPERT_2 322
#define PERK_ROGUE_FAST_HANDS_2 323
#define PERK_ROGUE_IMPROVED_EVASION 324
#define PERK_ROGUE_TRAP_SENSE_1 325
#define PERK_ROGUE_RESILIENCY 326
#define PERK_ROGUE_TRAP_SCAVENGER 327

/* TREE 2: MASTER THIEF - Tier 3 Perks (328-332) */
#define PERK_ROGUE_SKILL_MASTERY_3 328
#define PERK_ROGUE_TRAPFINDING_EXPERT_3 329
#define PERK_ROGUE_FAST_HANDS_3 330
#define PERK_ROGUE_SHADOW_STEP 331
#define PERK_ROGUE_TRAP_SENSE_2 332

/* TREE 2: MASTER THIEF - Tier 4 Perks (333-334) */
#define PERK_ROGUE_MASTER_THIEF_CAPSTONE 333
#define PERK_ROGUE_LEGENDARY_REFLEXES 334

/* TREE 3: SHADOW SCOUT - Tier 1 Perks (335-338) */
#define PERK_ROGUE_STEALTH_MASTERY_1 335
#define PERK_ROGUE_FLEET_OF_FOOT_1 336
#define PERK_ROGUE_AWARENESS_1 337
#define PERK_ROGUE_LIGHT_STEP 338

/* TREE 3: SHADOW SCOUT - Tier 2 Perks (339-345) */
#define PERK_ROGUE_STEALTH_MASTERY_2 339
#define PERK_ROGUE_FLEET_OF_FOOT_2 340
#define PERK_ROGUE_AWARENESS_2 341
#define PERK_ROGUE_HIDE_IN_PLAIN_SIGHT 342
#define PERK_ROGUE_SHADOW_STEP_TELEPORT 343
#define PERK_ROGUE_UNCANNY_DODGE_1 344
#define PERK_ROGUE_ACROBATICS_1 345

/* TREE 3: SHADOW SCOUT - Tier 3 Perks (346-351) */
#define PERK_ROGUE_STEALTH_MASTERY_3 346
#define PERK_ROGUE_FLEET_OF_FOOT_3 347
#define PERK_ROGUE_AWARENESS_3 348
#define PERK_ROGUE_UNCANNY_DODGE_2 349
#define PERK_ROGUE_ACROBATICS_2 350
#define PERK_ROGUE_VANISH 351

/* TREE 3: SHADOW SCOUT - Tier 4 Perks (352-353) */
#define PERK_ROGUE_SHADOW_MASTER 352
#define PERK_ROGUE_GHOST 353

/* ============================================================================
 * WARRIOR PERKS (400-499) - Fighter Class
 * ============================================================================ */

/* TREE 1: WEAPON MASTER - Tier I Perks (400-402) */
#define PERK_FIGHTER_WEAPON_FOCUS_1 400
#define PERK_FIGHTER_POWER_ATTACK_TRAINING 401
#define PERK_FIGHTER_CRITICAL_AWARENESS_1 402

/* TREE 1: WEAPON MASTER - Tier II Perks (403-407) */
#define PERK_FIGHTER_WEAPON_FOCUS_2 403
#define PERK_FIGHTER_WEAPON_SPECIALIZATION_1 404
#define PERK_FIGHTER_CLEAVING_STRIKE 405
#define PERK_FIGHTER_CRITICAL_AWARENESS_2 406
#define PERK_FIGHTER_IMPROVED_CRITICAL_THREAT 407

/* TREE 1: WEAPON MASTER - Tier III Perks (408-411) */
#define PERK_FIGHTER_WEAPON_FOCUS_3 408
#define PERK_FIGHTER_WEAPON_SPECIALIZATION_2 409
#define PERK_FIGHTER_GREAT_CLEAVE 410
#define PERK_FIGHTER_DEVASTATING_CRITICAL 411

/* TREE 2: DEFENDER - Tier I Perks (412-414) */
#define PERK_FIGHTER_ARMOR_TRAINING_1 412
#define PERK_FIGHTER_TOUGHNESS_1 413
#define PERK_FIGHTER_RESILIENCE 414

/* TREE 2: DEFENDER - Tier II Perks (415-419) */
#define PERK_FIGHTER_ARMOR_TRAINING_2 415
#define PERK_FIGHTER_SHIELD_MASTERY_1 416
#define PERK_FIGHTER_DEFENSIVE_STANCE 417
#define PERK_FIGHTER_IRON_WILL 418
#define PERK_FIGHTER_LIGHTNING_REFLEXES 419

/* TREE 2: DEFENDER - Tier III Perks (420-423) */
#define PERK_FIGHTER_ARMOR_TRAINING_3 420
#define PERK_FIGHTER_SHIELD_MASTERY_2 421
#define PERK_FIGHTER_IMPROVED_DAMAGE_REDUCTION 422
#define PERK_FIGHTER_STALWART 423

/* TREE 2: DEFENDER - Tier IV Perks (424-425) */
#define PERK_FIGHTER_IMMOVABLE_OBJECT 424
#define PERK_FIGHTER_LAST_STAND 425

/* TREE 3: TACTICAL FIGHTER - Tier I Perks (426-428) */
#define PERK_FIGHTER_COMBAT_REFLEXES_1 426
#define PERK_FIGHTER_IMPROVED_INITIATIVE_1 427
#define PERK_FIGHTER_MOBILITY_1 428

/* TREE 3: TACTICAL FIGHTER - Tier II Perks (429-433) */
#define PERK_FIGHTER_COMBAT_REFLEXES_2 429
#define PERK_FIGHTER_IMPROVED_TRIP 430
#define PERK_FIGHTER_IMPROVED_DISARM 431
#define PERK_FIGHTER_IMPROVED_SUNDER 432
#define PERK_FIGHTER_SPRING_ATTACK 433

/* TREE 4: LEGACY PERKS (434-445) */
#define PERK_FIGHTER_WEAPON_SPEC_1 434
#define PERK_FIGHTER_WEAPON_SPEC_2 435
#define PERK_FIGHTER_WEAPON_SPEC_3 436
#define PERK_FIGHTER_ARMOR_MASTERY_1 437
#define PERK_FIGHTER_ARMOR_MASTERY_2 438
#define PERK_FIGHTER_ARMOR_MASTERY_3 439
#define PERK_FIGHTER_SHIELD_EXPERTISE_1 440
#define PERK_FIGHTER_SHIELD_EXPERTISE_2 441
#define PERK_FIGHTER_TOUGHNESS 442
#define PERK_FIGHTER_PHYSICAL_RESISTANCE_1 443
#define PERK_FIGHTER_PHYSICAL_RESISTANCE_2 444
#define PERK_FIGHTER_PHYSICAL_RESISTANCE_3 445

/* ============================================================================
 * MONK PERKS (500-599)
 * ============================================================================ */

/* TREE 1: PATH OF THE IRON FIST - Tier 1 Perks (500-504) */
#define PERK_MONK_IMPROVED_UNARMED_STRIKE_I 500 /* +1 unarmed damage per rank, max 5 */
#define PERK_MONK_FISTS_OF_IRON 501             /* Bypasses 2 DR */
#define PERK_MONK_LIGHTNING_REFLEXES_I 502      /* +1 Reflex save per rank, max 3 */
#define PERK_MONK_SWEEPING_STRIKE 503           /* +2 trip bonus, can trip during flurry */
#define PERK_MONK_MEDITATION_FOCUS_I 504        /* +1 GP regen, +1 ki point per rank, max 3 */

/* TREE 1: PATH OF THE IRON FIST - Tier 2 Perks (505-510) */
#define PERK_MONK_IMPROVED_UNARMED_STRIKE_II                                                       \
  505 /* +1 unarmed damage per rank, lawful attacks, max 3 */
#define PERK_MONK_STUNNING_FIST_ENHANCEMENT 506 /* +2 stunning fis DC, +1 round duration */
#define PERK_MONK_IMPROVED_CRITICAL_UNARMED 507 /* 19-20 crit range */
#define PERK_MONK_TIGER_CLAW 508                /* +2 damage, bleeding 1d4 for 3 rounds */
#define PERK_MONK_ONE_WITH_WOOD_AND_STONE                                                          \
  509                              /* Can use quarterstaff/kama with monk abilities, +1 AC */
#define PERK_MONK_FLURRY_FOCUS 510 /* -1 flurry penalty, 10% chance extra attack */

/* TREE 1: PATH OF THE IRON FIST - Tier 3 Perks (511-516) */
#define PERK_MONK_IMPROVED_UNARMED_STRIKE_III                                                      \
  511                               /* +2 unarmed damage per rank, adamantine attacks, max 2 */
#define PERK_MONK_FISTS_OF_FURY 512 /* Increases Flurry Focus extra attack to 20% */
#define PERK_MONK_CRUSHING_BLOW 513 /* Ki point for +4d6 damage, ignores 10 DR */
#define PERK_MONK_IMPROVED_CRITICAL_UNARMED_II 514 /* 18-20 crit range */
#define PERK_MONK_POWER_STRIKE 515                 /* -1 to hit for +3 damage per rank, max 2 */

/* TREE 1: PATH OF THE IRON FIST - Tier 4 Capstone Perks (516-517) */
#define PERK_MONK_LEGENDARY_FIST 516    /* +2d6 damage, crit multiplier x3 */
#define PERK_MONK_SHATTERING_STRIKE 517 /* Ki point for +8d8 damage */

/* TREE 2: WAY OF THE SHADOW - Tier 1 Perks (518-524) */
#define PERK_MONK_SHADOW_STEP_I 518      /* +5 feet movement per rank (max 3) */
#define PERK_MONK_IMPROVED_HIDE_I 519    /* +2 to Stealth per rank (max 3) */
#define PERK_MONK_ACROBATIC_DEFENSE 520  /* +1 dodge AC, +2 to Acrobatics */
#define PERK_MONK_DEADLY_PRECISION_I 521 /* +1d6 sneak attack per rank (max 3) */

/* TREE 2: WAY OF THE SHADOW - Tier 2 Perks (525-530) */
#define PERK_MONK_SHADOW_STEP_II 525        /* +10 feet movement per rank (max 2) */
#define PERK_MONK_VANISHING_TECHNIQUE 526   /* Ki point to cast invisibility */
#define PERK_MONK_DEADLY_PRECISION_II 527   /* +1d6 sneak attack per rank (max 2) */
#define PERK_MONK_SHADOW_CLONE 528          /* Ki point to cast mirror image */
#define PERK_MONK_PRESSURE_POINT_STRIKE 529 /* 5% stun chance on sneak attacks */
#define PERK_MONK_SMOKE_BOMB 530            /* Ki point to cast darkness */

/* TREE 2: WAY OF THE SHADOW - Tier 3 Perks (531-535) */
#define PERK_MONK_SHADOW_STEP_III 531 /* +15 feet movement, ki point for waterwalk/spider climb */
#define PERK_MONK_DEADLY_PRECISION_III 532 /* +2d6 sneak attack, +3d6 on crits */
#define PERK_MONK_ASSASSINATE 533          /* +4d6 vs stunned/paralyzed */
#define PERK_MONK_SHADOW_FADE 534          /* 20% concealment, 50% in dim light */
#define PERK_MONK_BLINDING_SPEED 535       /* Ki point to cast haste */

/* TREE 2: WAY OF THE SHADOW - Tier 4 Perks (536-537) */
#define PERK_MONK_SHADOW_MASTER 536 /* Hide in plain sight, +4d6 sneak, greater invis */
#define PERK_MONK_VOID_STRIKE 537   /* Stunning fist for +8d6 force, ignores DR */

/* TREE 3: WAY OF THE FOUR ELEMENTS (538-580) */
/* TREE 3: WAY OF THE FOUR ELEMENTS - Tier 1 Perks (538-543) */
#define PERK_MONK_ELEMENTAL_ATTUNEMENT_I 538 /* +1 saves vs elemental, 1 DR per rank */
#define PERK_MONK_FANGS_OF_FIRE_SNAKE 539    /* Stunning fist for +1d6 fire on unarmed */
#define PERK_MONK_WATER_WHIP 540             /* Stunning fist for 3d6 damage + entangle */
#define PERK_MONK_GONG_OF_SUMMIT 541         /* Stunning fist for 3d6 sound + deafen */
#define PERK_MONK_FIST_OF_UNBROKEN_AIR 542   /* Stunning fist for force blast (30ft per rank) */
#define PERK_MONK_ELEMENTAL_RESISTANCE_I 543 /* Resistance 5 per rank to elements */

/* TREE 3: WAY OF THE FOUR ELEMENTS - Tier 2 Perks (544-551) */
#define PERK_MONK_ELEMENTAL_ATTUNEMENT_II 544 /* +2 saves vs elemental per rank, +1 stunning fist */
#define PERK_MONK_SHAPE_FLOWING_RIVER 545     /* 2 ki for wall of water */
#define PERK_MONK_SWEEPING_CINDER_STRIKE 546  /* 2 ki for 15ft cone 3d6 fire */
#define PERK_MONK_RUSH_OF_GALE_SPIRITS 547    /* 2 ki for gust of wind */
#define PERK_MONK_CLENCH_NORTH_WIND 548       /* 2 ki for ice prison */
#define PERK_MONK_ELEMENTAL_RESISTANCE_II 549 /* +5 to all resistances, change element free */
#define PERK_MONK_MIST_STANCE 550             /* 2 ki for gaseous form 1 min */
#define PERK_MONK_SWARMING_ICE_RABBIT 551     /* 2 ki for ice spike ranged 60ft 3d6 cold */
#define PERK_MONK_FLOWING_RIVER 552           /* 1 ki for AoE water damage + extinguish fire */
/* Tier 3 */
#define PERK_MONK_ELEMENTAL_ATTUNEMENT_III 553 /* +4 ki points, immune to one element per rank */
#define PERK_MONK_FLAMES_OF_PHOENIX 554        /* 2 ki for AoE 8d6 fire, set on fire */
#define PERK_MONK_WAVE_OF_ROLLING_EARTH 555    /* 1 ki for AoE 8d6 earth, knock prone */
#define PERK_MONK_RIDE_THE_WIND 556            /* 3 ki for fly 60ft 10 min */
#define PERK_MONK_ETERNAL_MOUNTAIN_DEFENSE 557 /* 1 ki for 5/- DR absorbs 100 HP */
#define PERK_MONK_FIST_OF_FOUR_THUNDERS 558    /* 3 ki 4d6 sound AoE + 3x3d10 lightning */
#define PERK_MONK_RIVER_OF_HUNGRY_FLAME 559    /* 4 ki wall of fire 20-ft 5d8 */
/* Tier 4 */
#define PERK_MONK_BREATH_OF_WINTER 560     /* 5 ki cone of cold 60-ft 12d6 */
#define PERK_MONK_ELEMENTAL_EMBODIMENT 561 /* 5 ki transform elemental 1 min */
#define PERK_MONK_AVATAR_OF_ELEMENTS 562   /* -2 ki cost, +2d6 damage, all elem immunity */

/* ============================================================================
 * DRUID PERKS (600-699)
 * ============================================================================ */

/* Nature's Warrior Tree - Tier 1 */
#define PERK_DRUID_WILD_SHAPE_ENHANCEMENT_1 600
#define PERK_DRUID_NATURAL_ARMOR_1 601
#define PERK_DRUID_NATURAL_WEAPONS_1 602
#define PERK_DRUID_PRIMAL_INSTINCT_1 603

/* Nature's Warrior Tree - Tier 2 */
#define PERK_DRUID_WILD_SHAPE_ENHANCEMENT_2 604
#define PERK_DRUID_NATURAL_ARMOR_2 605
#define PERK_DRUID_NATURAL_WEAPONS_2 606
#define PERK_DRUID_IMPROVED_WILD_SHAPE 607

/* Nature's Warrior Tree - Tier 3 */
#define PERK_DRUID_WILD_SHAPE_ENHANCEMENT_3 608
#define PERK_DRUID_NATURAL_ARMOR_3 609
#define PERK_DRUID_PRIMAL_INSTINCT_2 610
#define PERK_DRUID_MIGHTY_WILD_SHAPE 611

/* Nature's Warrior Tree - Tier 4 */
#define PERK_DRUID_ELEMENTAL_WILD_SHAPE 612
#define PERK_DRUID_PRIMAL_AVATAR 613
#define PERK_DRUID_NATURAL_FURY 614

/* Season's Herald Tree - Tier 1 */
#define PERK_DRUID_SPELL_POWER_1 615
#define PERK_DRUID_NATURES_FOCUS_1 616
#define PERK_DRUID_ELEMENTAL_MANIPULATION_1 617
#define PERK_DRUID_EFFICIENT_CASTER 618

/* Season's Herald Tree - Tier 2 */
#define PERK_DRUID_SPELL_POWER_2 619
#define PERK_DRUID_NATURES_FOCUS_2 620
#define PERK_DRUID_ELEMENTAL_MANIPULATION_2 621
#define PERK_DRUID_SPELL_CRITICAL 622

/* Season's Herald Tree - Tier 3 */
#define PERK_DRUID_SPELL_POWER_3 623
#define PERK_DRUID_STORM_CALLER 624
#define PERK_DRUID_ELEMENTAL_MANIPULATION_3 625
#define PERK_DRUID_NATURES_WRATH 626

/* Season's Herald Tree - Tier 4 */
#define PERK_DRUID_FORCE_OF_NATURE 627
#define PERK_DRUID_ELEMENTAL_MASTERY 628
#define PERK_DRUID_NATURES_VENGEANCE 629

/* Nature's Protector Tree - Tier 1 */
#define PERK_DRUID_HEALING_SPRING_1 630
#define PERK_DRUID_ANIMAL_BOND_1 631
#define PERK_DRUID_NATURAL_REMEDY_1 632
#define PERK_DRUID_NATURES_BLESSING 633

/* Nature's Protector Tree - Tier 2 */
#define PERK_DRUID_HEALING_SPRING_2 634
#define PERK_DRUID_ANIMAL_BOND_2 635
#define PERK_DRUID_NATURAL_REMEDY_2 636
#define PERK_DRUID_COMPANION_ENHANCEMENT 637

/* Nature's Protector Tree - Tier 3 */
#define PERK_DRUID_HEALING_SPRING_3 638
#define PERK_DRUID_ANIMAL_BOND_3 639
#define PERK_DRUID_REJUVENATION 640
#define PERK_DRUID_PACK_LEADER 641

/* Nature's Protector Tree - Tier 4 */
#define PERK_DRUID_NATURES_GUARDIAN 642
#define PERK_DRUID_VITAL_SURGE 643
#define PERK_DRUID_ALPHA_COMPANION 644

/* ============================================================================
 * BERSERKER PERKS (700-799) - Barbarian Class
 * ============================================================================ */

/* RAVAGER TREE (Offensive Fury) - Tier 1 Perks (700-703) */
#define PERK_BERSERKER_POWER_ATTACK_MASTERY_1 700
#define PERK_BERSERKER_RAGE_DAMAGE_1 701
#define PERK_BERSERKER_IMPROVED_CRITICAL_1 702
#define PERK_BERSERKER_CLEAVING_STRIKES 703

/* RAVAGER TREE - Tier 2 Perks (704-707) */
#define PERK_BERSERKER_POWER_ATTACK_MASTERY_2 704
#define PERK_BERSERKER_RAGE_DAMAGE_2 705
#define PERK_BERSERKER_BLOOD_FRENZY 706
#define PERK_BERSERKER_DEVASTATING_CRITICAL 707

/* RAVAGER TREE - Tier 3 Perks (708-711) */
#define PERK_BERSERKER_POWER_ATTACK_MASTERY_3 708
#define PERK_BERSERKER_OVERWHELMING_FORCE 709
#define PERK_BERSERKER_CRIMSON_RAGE 710
#define PERK_BERSERKER_CARNAGE 711

/* RAVAGER TREE - Tier 4 Perks (712-714) */
#define PERK_BERSERKER_FRENZIED_BERSERKER 712
#define PERK_BERSERKER_RELENTLESS_ASSAULT 713
#define PERK_BERSERKER_DEATH_FROM_ABOVE 714

/* OCCULT SLAYER TREE (Supernatural Resilience) - Tier 1 Perks (715-718) */
#define PERK_BERSERKER_THICK_SKIN_1 715
#define PERK_BERSERKER_DAMAGE_REDUCTION_1 716
#define PERK_BERSERKER_ELEMENTAL_RESISTANCE_1 717
#define PERK_BERSERKER_HARDY 718

/* OCCULT SLAYER TREE - Tier 2 Perks (719-722) */
#define PERK_BERSERKER_THICK_SKIN_2 719
#define PERK_BERSERKER_DAMAGE_REDUCTION_2 720
#define PERK_BERSERKER_ELEMENTAL_RESISTANCE_2 721
#define PERK_BERSERKER_SAVAGE_DEFIANCE 722

/* OCCULT SLAYER TREE - Tier 3 Perks (723-726) */
#define PERK_BERSERKER_DAMAGE_REDUCTION_3 723
#define PERK_BERSERKER_DEATHLESS_FRENZY 724
#define PERK_BERSERKER_SPELL_RESISTANCE 725
#define PERK_BERSERKER_PAIN_TOLERANCE 726

/* OCCULT SLAYER TREE - Tier 4 Perks (727-729) */
#define PERK_BERSERKER_UNSTOPPABLE 727
#define PERK_BERSERKER_INDOMITABLE_WILL 728
#define PERK_BERSERKER_RAGING_DEFENDER 729

/* PRIMAL WARRIOR TREE (Mobility & Tactics) - Tier 1 Perks (730-733) */
#define PERK_BERSERKER_FLEET_OF_FOOT_1 730
#define PERK_BERSERKER_INTIMIDATING_PRESENCE_1 731
#define PERK_BERSERKER_MIGHTY_LEAP 732
#define PERK_BERSERKER_THICK_HEADED 733

/* PRIMAL WARRIOR TREE - Tier 2 Perks (734-737) */
#define PERK_BERSERKER_FLEET_OF_FOOT_2 734
#define PERK_BERSERKER_INTIMIDATING_PRESENCE_2 735
#define PERK_BERSERKER_SPRINT 736
#define PERK_BERSERKER_CRIPPLING_BLOW 737

/* Tier 3 - Primal Warrior (738-741) */
#define PERK_BERSERKER_RECKLESS_ABANDON 738
#define PERK_BERSERKER_BLINDING_RAGE 739
#define PERK_BERSERKER_STUNNING_BLOW 740
#define PERK_BERSERKER_UNCANNY_DODGE_MASTERY 741

/* Tier 4 - Primal Warrior (742-744) */
#define PERK_BERSERKER_SAVAGE_CHARGE 742
#define PERK_BERSERKER_WAR_CRY 743
#define PERK_BERSERKER_EARTHSHAKER 744

/* OLD BARBARIAN PERKS - Legacy (750-754) */
#define PERK_BARBARIAN_RAGE_ENHANCEMENT 750
#define PERK_BARBARIAN_EXTENDED_RAGE_1 751
#define PERK_BARBARIAN_EXTENDED_RAGE_2 752
#define PERK_BARBARIAN_EXTENDED_RAGE_3 753
#define PERK_BARBARIAN_TOUGHNESS 754

/* ============================================================================
 * SORCERER PERKS (800-899)
 * ============================================================================ */
/* Not yet implemented */

/* ============================================================================
 * PALADIN PERKS (900-999)
 * ============================================================================ */

/* KNIGHT OF THE CHALICE TREE - Tier 1 Perks (900-903) */
#define PERK_PALADIN_EXTRA_SMITE_1 900
#define PERK_PALADIN_HOLY_WEAPON_1 901
#define PERK_PALADIN_SACRED_DEFENDER 902
#define PERK_PALADIN_FAITHFUL_STRIKE 903

/* KNIGHT OF THE CHALICE TREE - Tier 2 Perks (904-907) */
#define PERK_PALADIN_EXTRA_SMITE_2 904
#define PERK_PALADIN_HOLY_WEAPON_2 905
#define PERK_PALADIN_IMPROVED_SMITE 906
#define PERK_PALADIN_HOLY_BLADE 907

/* KNIGHT OF THE CHALICE TREE - Tier 3 Perks (908-911) */
#define PERK_PALADIN_DIVINE_MIGHT 908
#define PERK_PALADIN_EXORCISM_OF_THE_SLAIN 909
#define PERK_PALADIN_HOLY_SWORD 910
#define PERK_PALADIN_ZEALOUS_SMITE 911

/* KNIGHT OF THE CHALICE TREE - Tier 4 Perks (912-914) */
#define PERK_PALADIN_BLINDING_SMITE 912
#define PERK_PALADIN_OVERWHELMING_SMITE 913
#define PERK_PALADIN_SACRED_VENGEANCE 914

/* SACRED DEFENDER TREE - Tier 1 Perks (915-918) */
#define PERK_PALADIN_EXTRA_LAY_ON_HANDS_1 915
#define PERK_PALADIN_SHIELD_OF_FAITH_1 916
#define PERK_PALADIN_BULWARK_OF_DEFENSE 917
#define PERK_PALADIN_DEFENSIVE_STRIKE 918

/* SACRED DEFENDER TREE - Tier 2 Perks (919-922) */
#define PERK_PALADIN_EXTRA_LAY_ON_HANDS_2 919
#define PERK_PALADIN_SHIELD_OF_FAITH_2 920
#define PERK_PALADIN_HEALING_HANDS 921
#define PERK_PALADIN_SHIELD_GUARDIAN 922

/* SACRED DEFENDER TREE - Tier 3 Perks (923-926) */
#define PERK_PALADIN_AURA_OF_PROTECTION 923
#define PERK_PALADIN_SANCTUARY 924
#define PERK_PALADIN_MERCIFUL_TOUCH 925
#define PERK_PALADIN_BASTION_OF_DEFENSE 926

/* SACRED DEFENDER TREE - Tier 4 Perks (927-929) */
#define PERK_PALADIN_AURA_OF_LIFE 927
#define PERK_PALADIN_CLEANSING_TOUCH 928
#define PERK_PALADIN_DIVINE_SACRIFICE 929

/* DIVINE CHAMPION TREE - Tier 1 Perks (930-933) */
#define PERK_PALADIN_SPELL_FOCUS_1 930
#define PERK_PALADIN_TURN_UNDEAD_MASTERY_1 931
#define PERK_PALADIN_DIVINE_GRACE 932
#define PERK_PALADIN_RADIANT_AURA 933

/* DIVINE CHAMPION TREE - Tier 2 Perks (934-937) */
#define PERK_PALADIN_SPELL_FOCUS_2 934
#define PERK_PALADIN_TURN_UNDEAD_MASTERY_2 935
#define PERK_PALADIN_QUICKENED_BLESSING 936
#define PERK_PALADIN_CHANNEL_ENERGY_1 937

/* DIVINE CHAMPION TREE - Tier 3 Perks (938-941) */
#define PERK_PALADIN_SPELL_PENETRATION 938
#define PERK_PALADIN_DESTROY_UNDEAD 939
#define PERK_PALADIN_CHANNEL_ENERGY_2 940
#define PERK_PALADIN_AURA_OF_COURAGE_MASTERY 941

/* DIVINE CHAMPION TREE - Tier 4 Perks (942-944) */
#define PERK_PALADIN_MASS_CURE_WOUNDS 942
#define PERK_PALADIN_HOLY_AVENGER 943
#define PERK_PALADIN_BEACON_OF_HOPE 944

/* ============================================================================
 * RANGER PERKS (1000-1099)
 * ============================================================================ */

#define PERK_RANGER_FAVORED_ENEMY_1 1000
#define PERK_RANGER_FAVORED_ENEMY_2 1001
#define PERK_RANGER_FAVORED_ENEMY_3 1002
#define PERK_RANGER_TOUGHNESS 1003
#define PERK_RANGER_BOW_MASTERY_1 1004
#define PERK_RANGER_BOW_MASTERY_2 1005
#define PERK_RANGER_BOW_MASTERY_3 1006

/* Hunter Tree - Tier 1 */
#define PERK_RANGER_ARCHERS_FOCUS_I 1007
#define PERK_RANGER_STEADY_AIM_I 1008
#define PERK_RANGER_QUICK_DRAW 1009
#define PERK_RANGER_IMPROVED_CRITICAL_RANGED_I 1010

/* Hunter Tree - Tier 2 */
#define PERK_RANGER_ARCHERS_FOCUS_II 1011
#define PERK_RANGER_DEADLY_AIM 1012
#define PERK_RANGER_MANYSHOT 1013
#define PERK_RANGER_HUNTERS_MARK 1014

/* Hunter Tree - Tier 3 */
#define PERK_RANGER_IMPROVED_MANYSHOT 1015
#define PERK_RANGER_SNIPER 1016
#define PERK_RANGER_LONGSHOT 1017
#define PERK_RANGER_PINPOINT_ACCURACY 1018

/* Hunter Tree - Tier 4 */
#define PERK_RANGER_MASTER_ARCHER 1019
#define PERK_RANGER_ARROW_STORM 1020

/* Beast Master Tree - Tier 1 */
#define PERK_RANGER_ENHANCED_COMPANION_I 1021
#define PERK_RANGER_PACK_TACTICS_I 1022
#define PERK_RANGER_NATURAL_EMPATHY_I 1023
#define PERK_RANGER_SPELL_FOCUS_CONJURATION_I 1024

/* Beast Master Tree - Tier 2 */
#define PERK_RANGER_ENHANCED_COMPANION_II 1025
#define PERK_RANGER_FERAL_CHARGE 1026
#define PERK_RANGER_NATURES_REMEDY 1027
#define PERK_RANGER_SHARED_SPELLS 1028

/* Beast Master Tree - Tier 3 */
#define PERK_RANGER_ALPHA_BOND 1029
#define PERK_RANGER_COORDINATED_ATTACK 1030
#define PERK_RANGER_PRIMAL_VIGOR 1031
#define PERK_RANGER_GREATER_SUMMONS 1032

/* Beast Master Tree - Tier 4 */
#define PERK_RANGER_PRIMAL_AVATAR 1033
#define PERK_RANGER_NATURES_WRATH 1034

/* Wilderness Warrior Tree - Tier 1 */
#define PERK_RANGER_TWO_WEAPON_FOCUS_I 1035
#define PERK_RANGER_DUAL_STRIKE_I 1036
#define PERK_RANGER_FAVORED_ENEMY_MASTERY_I 1037
#define PERK_RANGER_RANGER_TOUGHNESS_I 1038

/* Wilderness Warrior Tree - Tier 2 */
#define PERK_RANGER_TWO_WEAPON_FOCUS_II 1039
#define PERK_RANGER_WW_TWO_WEAPON_FIGHTING 1040
#define PERK_RANGER_TEMPEST 1041
#define PERK_RANGER_FAVORED_ENEMY_SLAYER 1042

/* Wilderness Warrior Tree - Tier 3 */
#define PERK_RANGER_GREATER_WW_TWO_WEAPON_FIGHTING 1043
#define PERK_RANGER_WHIRLING_STEEL 1044
#define PERK_RANGER_DEADLY_HUNTER 1045
#define PERK_RANGER_CRIPPLING_STRIKE 1046

/* Wilderness Warrior Tree - Tier 4 */
#define PERK_RANGER_PERFECT_WW_TWO_WEAPON_FIGHTING 1047
#define PERK_RANGER_APEX_PREDATOR 1048

/* ============================================================================
 * BARD PERKS (1100-1199)
 * ============================================================================ */
/* Spellsinger Tree - Tier 1 */
#define PERK_BARD_SONGWEAVER_I 1100
#define PERK_BARD_ENCHANTERS_GUILE_I 1101
#define PERK_BARD_RESONANT_VOICE_I 1102
#define PERK_BARD_HARMONIC_CASTING 1103

/* Bard Spellsinger Tree Tier II */
#define PERK_BARD_SONGWEAVER_II 1104
#define PERK_BARD_ENCHANTERS_GUILE_II 1105
#define PERK_BARD_CRESCENDO 1106
#define PERK_BARD_SUSTAINING_MELODY 1107

/* Bard Spellsinger Tree Tier III */
#define PERK_BARD_MASTER_OF_MOTIFS 1108
#define PERK_BARD_DIRGE_OF_DISSONANCE 1109
#define PERK_BARD_HEIGHTENED_HARMONY 1110
#define PERK_BARD_PROTECTIVE_CHORUS 1111

/* Bard Spellsinger Tree Tier IV - Capstones */
#define PERK_BARD_SPELLSONG_MAESTRA 1112
#define PERK_BARD_ARIA_OF_STASIS 1113
#define PERK_BARD_SYMPHONIC_RESONANCE 1114
#define PERK_BARD_ENDLESS_REFRAIN 1115

/* Bard Warchanter Tree - Tier 1 */
#define PERK_BARD_BATTLE_HYMN_I 1116
#define PERK_BARD_DRUMMERS_RHYTHM_I 1117
#define PERK_BARD_RALLYING_CRY 1118
#define PERK_BARD_FROSTBITE_REFRAIN_I 1119

/* Bard Warchanter Tree - Tier 2 */
#define PERK_BARD_BATTLE_HYMN_II 1120
#define PERK_BARD_DRUMMERS_RHYTHM_II 1121
#define PERK_BARD_WARBEAT 1122
#define PERK_BARD_FROSTBITE_REFRAIN_II 1123

/* Bard Warchanter Tree - Tier 3 */
#define PERK_BARD_ANTHEM_OF_FORTITUDE 1124
#define PERK_BARD_COMMANDING_CADENCE 1125
#define PERK_BARD_STEEL_SERENADE 1126
#define PERK_BARD_BANNER_VERSE 1127

/* Bard Warchanter Tree - Tier 4 */
#define PERK_BARD_WARCHANTERS_DOMINANCE 1128
#define PERK_BARD_WINTERS_WAR_MARCH 1129

/* Bard Swashbuckler Tree - Tier 1 */
#define PERK_BARD_FENCERS_FOOTWORK_I 1130
#define PERK_BARD_PRECISE_STRIKE_I 1131
#define PERK_BARD_RIPOSTE_TRAINING_I 1132
#define PERK_BARD_FLOURISH 1133

/* Bard Swashbuckler Tree - Tier 2 */
#define PERK_BARD_FENCERS_FOOTWORK_II 1134
#define PERK_BARD_PRECISE_STRIKE_II 1135
#define PERK_BARD_DUELISTS_POISE 1136
#define PERK_BARD_AGILE_DISENGAGE 1137

/* Bard Swashbuckler Tree - Tier 3 */
#define PERK_BARD_PERFECT_TEMPO 1138
#define PERK_BARD_SHOWSTOPPER 1139
#define PERK_BARD_ACROBATIC_CHARGE 1140
#define PERK_BARD_FEINT_AND_FINISH 1141

/* Bard Swashbuckler Tree - Tier 4 (Capstone) */
#define PERK_BARD_SUPREME_STYLE 1142
#define PERK_BARD_CURTAIN_CALL 1143

/* ============================================================================
 * ALCHEMIST PERKS (1200-1299)
 * ============================================================================ */
/* Mutagenist - Tier 1 */
#define PERK_ALCHEMIST_MUTAGEN_I 1200
#define PERK_ALCHEMIST_HARDY_CONSTITUTION_I 1201
#define PERK_ALCHEMIST_ALCHEMICAL_REFLEXES 1202
#define PERK_ALCHEMIST_NATURAL_ARMOR 1203
/* Mutagenist Tree - Tier II */
#define PERK_ALCHEMIST_MUTAGEN_II 1204
#define PERK_ALCHEMIST_PERSISTENCE_MUTAGEN 1205
#define PERK_ALCHEMIST_INFUSED_WITH_VIGOR 1206
#define PERK_ALCHEMIST_CELLULAR_ADAPTATION 1207
/* Mutagenist Tree - Tier III */
#define PERK_ALCHEMIST_IMPROVED_MUTAGEN 1208
#define PERK_ALCHEMIST_UNSTABLE_MUTAGEN 1209
#define PERK_ALCHEMIST_UNIVERSAL_MUTAGEN 1210
#define PERK_ALCHEMIST_MUTAGENIC_MASTERY 1211
/* Mutagenist Tree - Tier IV (Capstones) */
#define PERK_ALCHEMIST_PERFECT_MUTAGEN 1212
#define PERK_ALCHEMIST_CHIMERIC_TRANSMUTATION 1213
/* Bomb Craftsman Tree - Tier I */
#define PERK_ALCHEMIST_ALCHEMICAL_BOMB_I 1214
#define PERK_ALCHEMIST_PRECISE_BOMBS_PERK 1215
#define PERK_ALCHEMIST_SPLASH_DAMAGE 1216
#define PERK_ALCHEMIST_QUICK_BOMB 1217
/* Bomb Craftsman Tree - Tier II */
#define PERK_ALCHEMIST_ALCHEMICAL_BOMB_II 1218
#define PERK_ALCHEMIST_ELEMENTAL_BOMB 1219
#define PERK_ALCHEMIST_CONCUSSIVE_BOMB 1220
#define PERK_ALCHEMIST_POISON_BOMB 1221
/* Bomb Craftsman Tree - Tier III */
#define PERK_ALCHEMIST_INFERNO_BOMB 1222
#define PERK_ALCHEMIST_CLUSTER_BOMB 1223
#define PERK_ALCHEMIST_CALCULATED_THROW 1224
#define PERK_ALCHEMIST_BOMB_MASTERY 1225
/* Bomb Craftsman Tree - Tier IV (Capstones) */
#define PERK_ALCHEMIST_BOMBARDIER_SAVANT 1226
#define PERK_ALCHEMIST_VOLATILE_CATALYST 1227
/* Extract Master Tree - Tier I */
#define PERK_ALCHEMIST_ALCHEMICAL_EXTRACT_I 1228
#define PERK_ALCHEMIST_INFUSION_I 1229
#define PERK_ALCHEMIST_SWIFT_EXTRACTION 1230
#define PERK_ALCHEMIST_RESONANT_EXTRACT 1231
#define PERK_ALCHEMIST_ALCHEMICAL_EXTRACT_II 1232
#define PERK_ALCHEMIST_INFUSION_II 1233
#define PERK_ALCHEMIST_CONCENTRATED_ESSENCE 1234
#define PERK_ALCHEMIST_PERSISTENT_EXTRACTION 1235
/* Extract Master Tree - Tier III */
#define PERK_ALCHEMIST_HEALING_EXTRACTION 1236
#define PERK_ALCHEMIST_ALCHEMICAL_COMPATIBILITY 1237
#define PERK_ALCHEMIST_DISCOVERY_EXTRACTION 1238
#define PERK_ALCHEMIST_MASTER_ALCHEMIST 1239
/* Extract Master Tree - Tier IV (Capstones) */
#define PERK_ALCHEMIST_ETERNAL_EXTRACT 1240
#define PERK_ALCHEMIST_QUINTESSENTIAL_EXTRACTION 1241

/* ============================================================================
 * PSIONICIST PERKS (1300-1399)
 * ============================================================================ */
/* Telepathic Control - Tier I */
#define PERK_PSIONICIST_MIND_SPIKE_I 1300
#define PERK_PSIONICIST_SUGGESTION_PRIMER 1301
#define PERK_PSIONICIST_PSIONIC_DISRUPTOR_I 1302
#define PERK_PSIONICIST_FOCUS_CHANNELING 1303

/* Telepathic Control - Tier II */
#define PERK_PSIONICIST_MIND_SPIKE_II 1304
#define PERK_PSIONICIST_OVERWHELM 1305
#define PERK_PSIONICIST_PSIONIC_DISRUPTOR_II 1306
#define PERK_PSIONICIST_LINKED_MENACE 1307
/* Telepathic Control - Tier III */
#define PERK_PSIONICIST_DOMINION 1308
#define PERK_PSIONICIST_PSYCHIC_SUNDERING 1309
#define PERK_PSIONICIST_MENTAL_BACKLASH 1310
#define PERK_PSIONICIST_PIERCING_WILL 1311
/* Telepathic Control - Tier IV (Capstones) */
#define PERK_PSIONICIST_ABSOLUTE_GEAS 1312
#define PERK_PSIONICIST_HIVE_COMMANDER 1313
/* Psychokinetic Arsenal - Tier I */
#define PERK_PSIONICIST_KINETIC_EDGE_I 1314
#define PERK_PSIONICIST_FORCE_SCREEN_ADEPT 1315
#define PERK_PSIONICIST_VECTOR_SHOVE 1316
#define PERK_PSIONICIST_ENERGY_SPECIALIZATION 1317
/* Psychokinetic Arsenal - Tier II */
#define PERK_PSIONICIST_KINETIC_EDGE_II 1318
#define PERK_PSIONICIST_DEFLECTIVE_SCREEN 1319
#define PERK_PSIONICIST_ACCELERATED_MANIFEST 1320
#define PERK_PSIONICIST_ENERGY_RETORT_PERK 1321
/* Psychokinetic Arsenal - Tier III */
#define PERK_PSIONICIST_KINETIC_EDGE_III 1322
#define PERK_PSIONICIST_GRAVITY_WELL 1323
#define PERK_PSIONICIST_FORCE_AEGIS 1324
#define PERK_PSIONICIST_KINETIC_CRUSH 1325
/* Psychokinetic Arsenal - Tier IV (Capstones) */
#define PERK_PSIONICIST_SINGULAR_IMPACT 1326
#define PERK_PSIONICIST_PERFECT_DEFLECTION 1327
/* Metacreative Genius - Tier I */
#define PERK_PSIONICIST_ECTOPLASMIC_ARTISAN_I 1328
#define PERK_PSIONICIST_SHARD_VOLLEY 1329
#define PERK_PSIONICIST_HARDENED_CONSTRUCTS_I 1330
#define PERK_PSIONICIST_FABRICATE_FOCUS 1331

/* Metacreative Genius - Tier II */
#define PERK_PSIONICIST_ECTOPLASMIC_ARTISAN_II 1332
#define PERK_PSIONICIST_SHARDSTORM 1333
#define PERK_PSIONICIST_HARDENED_CONSTRUCTS_II 1334
#define PERK_PSIONICIST_RAPID_MANIFESTER 1335

/* Metacreative Genius - Tier III */
#define PERK_PSIONICIST_ECTOPLASMIC_ARTISAN_III 1336
#define PERK_PSIONICIST_EMPOWERED_CREATION 1337
#define PERK_PSIONICIST_CONSTRUCT_COMMANDER 1338
#define PERK_PSIONICIST_SELF_FORGED 1339

/* Metacreative Genius - Tier IV (Capstones) */
#define PERK_PSIONICIST_ASTRAL_JUGGERNAUT 1340
#define PERK_PSIONICIST_PERFECT_FABRICATOR 1341

/* ============================================================================
 * BLACKGUARD PERKS (1400-1499)
 * ============================================================================ */
/* TREE A: Tyranny & Fear - Tier 1 */
#define PERK_BLACKGUARD_DREAD_PRESENCE 1400
#define PERK_BLACKGUARD_INTIMIDATING_SMITE 1401
#define PERK_BLACKGUARD_CRUEL_EDGE 1402
#define PERK_BLACKGUARD_COMMAND_THE_WEAK 1403

/* TREE A: Tyranny & Fear - Tier 2 */
#define PERK_BLACKGUARD_AURA_OF_COWARDICE_PERK 1404 /* enhances existing aura feat */
#define PERK_BLACKGUARD_TERROR_TACTICS 1405
#define PERK_BLACKGUARD_BLACK_SERAPH_STEP 1406
#define PERK_BLACKGUARD_NIGHTMARISH_VISAGE 1407

/* TREE A: Tyranny & Fear - Tier 3 */
#define PERK_BLACKGUARD_PARALYZING_DREAD 1408
#define PERK_BLACKGUARD_DESPAIR_HARVEST 1409
#define PERK_BLACKGUARD_SHACKLES_OF_AWE 1410
#define PERK_BLACKGUARD_PROFANE_DOMINION 1411

/* TREE A: Tyranny & Fear - Tier 4 (Capstones) */
#define PERK_BLACKGUARD_SOVEREIGN_OF_TERROR 1412
#define PERK_BLACKGUARD_MIDNIGHT_EDICT 1413

/* TREE A: Tyranny & Fear - Tier 3 */
#define PERK_BLACKGUARD_PARALYZING_DREAD 1408
#define PERK_BLACKGUARD_DESPAIR_HARVEST 1409
#define PERK_BLACKGUARD_SHACKLES_OF_AWE 1410
#define PERK_BLACKGUARD_PROFANE_DOMINION 1411

/* TREE A: Tyranny & Fear - Tier 4 (Capstones) */
#define PERK_BLACKGUARD_SOVEREIGN_OF_TERROR 1412
#define PERK_BLACKGUARD_MIDNIGHT_EDICT 1413

/* TREE B: Profane Might - Tier 1 */
#define PERK_BLACKGUARD_VILE_STRIKE 1414
#define PERK_BLACKGUARD_CRUEL_MOMENTUM 1415
#define PERK_BLACKGUARD_DARK_CHANNEL 1416
#define PERK_BLACKGUARD_BRUTAL_OATH 1417

/* TREE B: Profane Might - Tier 2 */
#define PERK_BLACKGUARD_RAVAGING_SMITE 1418
#define PERK_BLACKGUARD_PROFANE_WEAPON_BOND 1419
#define PERK_BLACKGUARD_RELENTLESS_ASSAULT 1420
#define PERK_BLACKGUARD_SANGUINE_BARRIER 1421

/* TREE B: Profane Might - Tier 3 */
#define PERK_BLACKGUARD_DOOM_CLEAVE 1422
#define PERK_BLACKGUARD_SOUL_REND 1423
#define PERK_BLACKGUARD_BLACKENED_PRECISION 1424
#define PERK_BLACKGUARD_UNHOLY_BLITZ 1425

/* TREE B: Profane Might - Tier 4 (Capstones) */
#define PERK_BLACKGUARD_AVATAR_OF_PROFANITY 1426
#define PERK_BLACKGUARD_CATACLYSMIC_SMITE 1427

/* TREE C: Unholy Resilience - Tier 1 */
#define PERK_BLACKGUARD_PROFANE_FORTITUDE 1428
#define PERK_BLACKGUARD_DARK_AEGIS 1429
#define PERK_BLACKGUARD_GRAVEBORN_VIGOR 1430
#define PERK_BLACKGUARD_SINISTER_RECOVERY 1431

/* TREE C: Unholy Resilience - Tier 2 */
#define PERK_BLACKGUARD_AURA_OF_DESECRATION 1432
#define PERK_BLACKGUARD_FELL_WARD 1433
#define PERK_BLACKGUARD_DEFIANT_HIDE 1434
#define PERK_BLACKGUARD_SHADE_STEP 1435

/* TREE C: Unholy Resilience - Tier 3 */
#define PERK_BLACKGUARD_NECROTIC_REGENERATION 1436
#define PERK_BLACKGUARD_UNHOLY_FORTIFICATION 1437
#define PERK_BLACKGUARD_BLASPHEMOUS_WARDING 1438
#define PERK_BLACKGUARD_RESILIENT_CORRUPTION 1439

/* TREE C: Unholy Resilience - Tier 4 (Capstone) */
#define PERK_BLACKGUARD_UNDYING_VIGOR 1440
/* New Blackguard Unholy Resilience Tier 3 additions */
#define PERK_BLACKGUARD_SOUL_CARAPACE 1441
#define PERK_BLACKGUARD_WARDING_MALICE 1442
#define PERK_BLACKGUARD_BLACKGUARDS_REPRISAL 1443

/* Inquisitor Perks - Judgment & Spellcasting Tree (Tier 1) */
#define PERK_INQUISITOR_EMPOWERED_JUDGMENT 1444
#define PERK_INQUISITOR_SWIFT_SPELLCASTER 1445
#define PERK_INQUISITOR_SPELL_FOCUS_DIVINATION 1446
#define PERK_INQUISITOR_JUDGMENT_RECOVERY 1447

/* Inquisitor Perks - Judgment & Spellcasting Tree (Tier 2) */
#define PERK_INQUISITOR_ENHANCED_BANE 1448
#define PERK_INQUISITOR_DIVINE_RESILIENCE 1449
#define PERK_INQUISITOR_SPELL_PENETRATION 1450
#define PERK_INQUISITOR_PERSISTENT_JUDGMENT 1451

/* Inquisitor Perks - Judgment & Spellcasting Tree (Tier 3) */
#define PERK_INQUISITOR_GREATER_JUDGMENT 1452
#define PERK_INQUISITOR_SPELL_METAMASTERY 1453
#define PERK_INQUISITOR_RIGHTEOUS_STRIKE 1454
#define PERK_INQUISITOR_VERSATILE_JUDGMENT 1455
/* Inquisitor Perks - Judgment & Spellcasting Tree (Tier 4) */
#define PERK_INQUISITOR_JUDGMENT_MASTERY 1456
#define PERK_INQUISITOR_DIVINE_SPELLSTRIKE 1457
#define PERK_INQUISITOR_INEXORABLE_JUDGMENT 1458
#define PERK_INQUISITOR_SUPREME_SPELLCASTING 1459

/* Inquisitor Perks - Hunter's Arsenal Tree (Tier 1) */
#define PERK_INQUISITOR_STUDIED_TARGET 1460
#define PERK_INQUISITOR_FAVORED_TERRAIN 1461
#define PERK_INQUISITOR_HUNTERS_PRECISION 1462
#define PERK_INQUISITOR_TRACK_AND_HUNT 1463

/* Inquisitor Perks - Hunter's Arsenal Tree (Tier 2) */
#define PERK_INQUISITOR_FAVORED_ENEMY_ENHANCEMENT 1464
#define PERK_INQUISITOR_AMBUSH_PREDATOR 1465
#define PERK_INQUISITOR_TERRAIN_MASTERY 1466
#define PERK_INQUISITOR_HUNTERS_ENDURANCE 1467

/* Inquisitor Perks - Hunter's Arsenal Tree (Tier 3) */
#define PERK_INQUISITOR_DEADLY_AIM 1468
#define PERK_INQUISITOR_MASTER_TRACKER 1469
#define PERK_INQUISITOR_WILDERNESS_STRIDE 1470
#define PERK_INQUISITOR_PREYS_WEAKNESS 1471

/* Inquisitor Perks - Hunter's Arsenal Tree (Tier 4) */
#define PERK_INQUISITOR_SUPREME_HUNTER 1472
#define PERK_INQUISITOR_LEGENDARY_TRACKER 1473
#define PERK_INQUISITOR_INSTANT_DEATH 1474
#define PERK_INQUISITOR_PERFECT_PREDATOR 1475

/* Inquisitor Perks - Investigation & Perception Tree (Tier 1) */
#define PERK_INQUISITOR_KEEN_SENSES 1476
#define PERK_INQUISITOR_READ_INTENTIONS 1477
#define PERK_INQUISITOR_LORE_MASTER 1478
#define PERK_INQUISITOR_DETECT_MAGIC_NATURAL 1479

/* Inquisitor Perks - Investigation & Perception Tree (Tier 2) */
#define PERK_INQUISITOR_DISCERN_LIES 1480
#define PERK_INQUISITOR_MONSTER_KNOWLEDGE 1481
#define PERK_INQUISITOR_SCENT_OF_MAGIC 1482
#define PERK_INQUISITOR_INVESTIGATORS_EYE 1483

/* Inquisitor Perks - Investigation & Perception Tree (Tier 3) */
#define PERK_INQUISITOR_TRUE_SEEING 1484
#define PERK_INQUISITOR_TELEPATHIC_BOND 1485
#define PERK_INQUISITOR_AURA_READING 1486
#define PERK_INQUISITOR_PERFECT_RECALL 1487

/* Inquisitor Perks - Investigation & Perception Tree (Tier 4) */
#define PERK_INQUISITOR_MASTER_TACTICIAN 1488
#define PERK_INQUISITOR_LEGENDARY_RESILIENCE 1489
#define PERK_INQUISITOR_PERFECT_ADAPTATION 1490
#define PERK_INQUISITOR_SUPREMACY 1491

/* ============================================================================
 * INQUISITOR PERKS (1500-1599)
 * ============================================================================ */
/* Implemented: Judgment & Spellcasting Tree Tier 1 (1444-1447) */
/* Implemented: Judgment & Spellcasting Tree Tier 2 (1448-1451) */
/* Implemented: Judgment & Spellcasting Tree Tier 3 (1452-1455) */
/* Implemented: Judgment & Spellcasting Tree Tier 4 (1456-1459) */
/* Implemented: Hunter's Arsenal Tree Tier 1 (1460-1463) */
/* Implemented: Hunter's Arsenal Tree Tier 2 (1464-1467) */
/* Implemented: Hunter's Arsenal Tree Tier 3 (1468-1471) */
/* Implemented: Hunter's Arsenal Tree Tier 4 (1472-1475) */
/* Implemented: Investigation & Perception Tree Tier 1 (1476-1479) */
/* Implemented: Investigation & Perception Tree Tier 2 (1480-1483) */
/* Implemented: Investigation & Perception Tree Tier 3 (1484-1487) */
/* Implemented: Investigation & Perception Tree Tier 4 (1488-1491) */

/* ============================================================================
 * SUMMONER PERKS (1600-1699)
 * ============================================================================ */
/* Not yet implemented */

/* ============================================================================
 * WARLOCK PERKS (1700-1799)
 * ============================================================================ */
/* Not yet implemented */

/* ============================================================================
 * ARTIFICER PERKS (1800-1899)
 * ============================================================================ */
/* Not yet implemented */

/* ============================================================================
 * TOTAL PERK COUNT
 * ============================================================================ */
/* Total number of defined perks - update this as perks are added */
#define NUM_PERKS 1492
/* Bytes of the perk toggle bitfield, one bit per perk id */
#define PERK_TOGGLE_BYTES ((NUM_PERKS + 7) / 8)

/* alchemist */
#define NUM_DISCOVERIES_KNOWN 20
#define MAX_BOMBS_ALLOWED 50
#define NUM_ALC_DISCOVERIES 44
#define NUM_GR_ALC_DISCOVERIES 5

// Paladin Mercies
#define PALADIN_MERCY_NONE 0
#define PALADIN_MERCY_DECEIVED 1
#define PALADIN_MERCY_FATIGUED 2
#define PALADIN_MERCY_SHAKEN 3
#define PALADIN_MERCY_DAZED 4
#define PALADIN_MERCY_ENFEEBLED 5
#define PALADIN_MERCY_STAGGERED 6
#define PALADIN_MERCY_CONFUSED 7
#define PALADIN_MERCY_CURSED 8
#define PALADIN_MERCY_FRIGHTENED 9
#define PALADIN_MERCY_INJURED 10
#define PALADIN_MERCY_NAUSEATED 11
#define PALADIN_MERCY_POISONED 12
#define PALADIN_MERCY_BLINDED 13
#define PALADIN_MERCY_DEAFENED 14
#define PALADIN_MERCY_ENSORCELLED 15
#define PALADIN_MERCY_PARALYZED 16
#define PALADIN_MERCY_STUNNED 17

#define NUM_PALADIN_MERCIES 18

// Blackguard Cruelties
#define BLACKGUARD_CRUELTY_NONE 0
#define BLACKGUARD_CRUELTY_FATIGUED 1
#define BLACKGUARD_CRUELTY_SHAKEN 2
#define BLACKGUARD_CRUELTY_SICKENED 3
#define BLACKGUARD_CRUELTY_DAZED 4
#define BLACKGUARD_CRUELTY_DISEASED 5
#define BLACKGUARD_CRUELTY_STAGGERED 6
#define BLACKGUARD_CRUELTY_CURSED 7
#define BLACKGUARD_CRUELTY_FRIGHTENED 8
#define BLACKGUARD_CRUELTY_NAUSEATED 9
#define BLACKGUARD_CRUELTY_POISONED 10
#define BLACKGUARD_CRUELTY_BLINDED 11
#define BLACKGUARD_CRUELTY_DEAFENED 12
#define BLACKGUARD_CRUELTY_PARALYZED 13
#define BLACKGUARD_CRUELTY_STUNNED 14

#define NUM_BLACKGUARD_CRUELTIES 15

// Blackguard fiendish boons
#define FIENDISH_BOON_NONE 0
#define FIENDISH_BOON_FLAMING 1
#define FIENDISH_BOON_KEEN 2
#define FIENDISH_BOON_VICIOUS 3
#define FIENDISH_BOON_ANARCHIC 4
#define FIENDISH_BOON_FLAMING_BURST 5
#define FIENDISH_BOON_UNHOLY 6
#define FIENDISH_BOON_WOUNDING 7
#define FIENDISH_BOON_SPEED 8
#define FIENDISH_BOON_VORPAL 9

#define NUM_FIENDISH_BOONS 10

#define CHANNEL_ENERGY_TYPE_NONE 0
#define CHANNEL_ENERGY_TYPE_POSITIVE 1
#define CHANNEL_ENERGY_TYPE_NEGATIVE 2

// Inquisitor Judgments
#define INQ_JUDGEMENT_NONE 0
#define INQ_JUDGEMENT_DESTRUCTION 1
#define INQ_JUDGEMENT_HEALING 2
#define INQ_JUDGEMENT_JUSTICE 3
#define INQ_JUDGEMENT_PIERCING 4
#define INQ_JUDGEMENT_PROTECTION 5
#define INQ_JUDGEMENT_PURITY 6
#define INQ_JUDGEMENT_RESILIENCY 7
#define INQ_JUDGEMENT_RESISTANCE 8

#define NUM_INQ_JUDGEMENTS 9

/* Combat feats that apply to a specific weapon type */
#define CFEAT_IMPROVED_CRITICAL 0
#define CFEAT_WEAPON_FINESSE 1
#define CFEAT_WEAPON_FOCUS 2
#define CFEAT_WEAPON_SPECIALIZATION 3
#define CFEAT_GREATER_WEAPON_FOCUS 4
#define CFEAT_GREATER_WEAPON_SPECIALIZATION 5
#define CFEAT_IMPROVED_WEAPON_FINESSE 6
#define CFEAT_SKILL_FOCUS 7
#define CFEAT_EXOTIC_WEAPON_PROFICIENCY 8
#define CFEAT_MONKEY_GRIP 9
#define CFEAT_FAVORED_ENEMY 10
#define CFEAT_EPIC_SKILL_FOCUS 11
#define CFEAT_POWER_CRITICAL 12
#define CFEAT_WEAPON_MASTERY 13
#define CFEAT_WEAPON_FLURRY 14
#define CFEAT_WEAPON_SUPREMACY 15
#define CFEAT_TRIPLE_CRIT 16
#define CFEAT_EPIC_WEAPON_SPECIALIZATION 17
#define CFEAT_OVERWHELMING_CRITICAL 18
#define CFEAT_DEVASTATING_CRITICAL 19
/**/
#define NUM_CFEATS 20
/**/

/* Spell feats that apply to a specific school of spells */
#define SFEAT_SPELL_FOCUS 0
#define SFEAT_GREATER_SPELL_FOCUS 1
#define SFEAT_EPIC_SPELL_FOCUS 2
#define NUM_SFEATS 3

// Skill feats that apply to a specific skill
#define SKFEAT_SKILL_FOCUS 0
#define SKFEAT_EPIC_SKILL_FOCUS 1
#define NUM_SKFEATS 2 /* if this is changed, load_skill_focus() must be modified */

// Sorcerer bloodline feats
#define BLFEAT_DRACONIC 0
#define NUM_BLFEATS 1

/* object-related defines */
/* Item types: used by obj_data.obj_flags.type_flag */
/* make sure to add to - display_item_object_values() */
#define ITEM_LIGHT 1           /**< Item is a light source */
#define ITEM_SCROLL 2          /**< Item is a scroll */
#define ITEM_WAND 3            /**< Item is a wand */
#define ITEM_STAFF 4           /**< Item is a staff	*/
#define ITEM_WEAPON 5          /**< Item is a weapon */
#define ITEM_FURNITURE 6       /**< Sittable Furniture */
#define ITEM_FIREWEAPON 7      /* deprecated - ranged weapon */
#define ITEM_TREASURE 8        /**< Item is a treasure, not gold */
#define ITEM_ARMOR 9           /**< Item is armor */
#define ITEM_POTION 10         /**< Item is a potion */
#define ITEM_WORN 11           /**< General worn item */
#define ITEM_OTHER 12          /**< Misc object */
#define ITEM_TRASH 13          /**< Trash - shopkeepers won't buy */
#define ITEM_MISSILE 14        /* missile/ammo (for ranged weapon) */
#define ITEM_CONTAINER 15      /**< Item is a container */
#define ITEM_NOTE 16           /**< Item is note */
#define ITEM_DRINKCON 17       /**< Item is a drink container */
#define ITEM_KEY 18            /**< Item is a key */
#define ITEM_FOOD 19           /**< Item is food */
#define ITEM_MONEY 20          /**< Item is money (gold) */
#define ITEM_PEN 21            /**< Item is a pen */
#define ITEM_BOAT 22           /**< Item is a boat */
#define ITEM_FOUNTAIN 23       /**< Item is a fountain */
#define ITEM_CLANARMOR 24      /**< Item is clan armor */
#define ITEM_CRYSTAL 25        /* crafting crystal */
#define ITEM_ESSENCE 26        /* component for crafting */
#define ITEM_MATERIAL 27       /* material for crafting */
#define ITEM_SPELLBOOK 28      /* spellbook for wizard types */
#define ITEM_PORTAL 29         /* portal between two locations */
#define ITEM_PLANT 30          /* for transport via plants spell */
#define ITEM_TRAP 31           /* traps */
#define ITEM_TELEPORT 32       /* triggers teleport on command */
#define ITEM_POISON 33         /* apply poison to weapon */
#define ITEM_SUMMON 34         /* summons mob on command */
#define ITEM_SWITCH 35         /* activation mechanism */
#define ITEM_AMMO_POUCH 36     /* ammo pouch mechanic for missile weapons */
#define ITEM_PICK 37           /* pick used for opening locks bonus */
#define ITEM_INSTRUMENT 38     /* instrument used for bard song */
#define ITEM_DISGUISE 39       /* disguise kit used for disguise command */
#define ITEM_WALL 40           /* magical wall (like wall of flames spell) */
#define ITEM_BOWL 41           /* bowl for mixing recipes */
#define ITEM_INGREDIENT 42     /* ingredient used with bowl for recipes */
#define ITEM_BLOCKER 43        /* stops movement in direction X */
#define ITEM_WAGON 44          /* used for carrying resources for trade */
#define ITEM_RESOURCE 45       /* used for trade with wagon */
#define ITEM_PET 46            /* object will convert into a mobile follower upon purchase */
#define ITEM_BLUEPRINT 47      /* NewCraft, recipe for crafting item */
#define ITEM_TREASURE_CHEST 48 /* used with the loot command. */
#define ITEM_HUNT_TROPHY 49    // used to mark a hunt target mob
#define ITEM_WEAPON_OIL 50
#define ITEM_GEAR_OUTFIT 51
#define ITEM_DRINK 52   // Used for the nerw drink system.  Replaces drink containers and fountains.
#define ITEM_VEHICLE 53 // General vehicle object (for CWG style)
#define ITEM_SHIP_OBJECT 54   // Outcast style ship object
#define ITEM_VESSEL 55        // Unified vessel system object
#define ITEM_GREYHAWK_SHIP 56 // Greyhawk ship object type (type 57 conflicts resolved to 56)
/* make sure to add to - display_item_object_values() */
#define ITEM_CRAFTING_TOOL 57 // Crafting tool for item creation
#define NUM_ITEM_TYPES 58     /** Total number of item types.*/

/* reference notes on homeland-port */
/* swapped free1 (7) with fireweapon, swapped free2 (14) with missile
#define ITEM_SHIP 28 // travel on oceans -> ITEM_BOAT (22) */

/** Lootboxes / Treaure chests **/
/* quality of items in chest */
#define LOOTBOX_LEVEL_UNDEFINED 0
#define LOOTBOX_LEVEL_MUNDANE 1
#define LOOTBOX_LEVEL_MINOR 2
#define LOOTBOX_LEVEL_TYPICAL 3
#define LOOTBOX_LEVEL_MEDIUM 4
#define LOOTBOX_LEVEL_MAJOR 5
#define LOOTBOX_LEVEL_SUPERIOR 6
/******/
#define NUM_LOOTBOX_LEVELS 7
/******/

/* treasure type for lootbox */
#define LOOTBOX_TYPE_UNDEFINED 0
#define LOOTBOX_TYPE_GENERIC 1
#define LOOTBOX_TYPE_WEAPON 2
#define LOOTBOX_TYPE_ARMOR 3
#define LOOTBOX_TYPE_CONSUMABLE 4
#define LOOTBOX_TYPE_TRINKET 5
#define LOOTBOX_TYPE_GOLD 6
#define LOOTBOX_TYPE_CRYSTAL 7
/******/
#define NUM_LOOTBOX_TYPES 8
/******/

#define OUTFIT_TYPE_WEAPON 1
#define OUTFIT_TYPE_ARMOR_SET 2

#define NUM_OUTFIT_TYPES 2

#define OUTFIT_VAL_TYPE 0
#define OUTFIT_VAL_BONUS 1
#define OUTFIT_VAL_MATERIAL 2
#define OUTFIT_VAL_APPLY_LOC 3
#define OUTFIT_VAL_APPLY_MOD 4
#define OUTFIT_VAL_APPLY_BONUS 5
#define OUTFIT_VAL_HEAD_APPLY_LOC 6
#define OUTFIT_VAL_HEAD_APPLY_MOD 7
#define OUTFIT_VAL_HEAD_APPLY_BONUS 8
#define OUTFIT_VAL_ARMS_APPLY_LOC 9
#define OUTFIT_VAL_ARMS_APPLY_MOD 10
#define OUTFIT_VAL_ARMS_APPLY_BONUS 11
#define OUTFIT_VAL_LEGS_APPLY_LOC 12
#define OUTFIT_VAL_LEGS_APPLY_MOD 13
#define OUTFIT_VAL_LEGS_APPLY_BONUS 14

/* Item profs: used by obj_data.obj_flags.prof_flag
 * constants.c = item_profs */
/* categories */
#define WEAPON_PROFICIENCY 0
#define ARMOR_PROFICIENCY 1
#define SHIELD_PROFICIENCY 2
/* weapons */
#define ITEM_PROF_NONE 0     // no proficiency required
#define ITEM_PROF_MINIMAL 1  //  "Minimal Weapon Proficiency"
#define ITEM_PROF_BASIC 2    //  "Basic Weapon Proficiency"
#define ITEM_PROF_ADVANCED 3 //  "Advanced Weapon Proficiency"
#define ITEM_PROF_MASTER 4   //  "Master Weapon Proficiency"
#define ITEM_PROF_EXOTIC 5   //  "Exotic Weapon Proficiency"
#define NUM_WEAPON_PROFS 6
/* armor */
#define ITEM_PROF_LIGHT_A 6  // light armor prof
#define ITEM_PROF_MEDIUM_A 7 // medium armor prof
#define ITEM_PROF_HEAVY_A 8  // heavy armor prof
#define NUM_ARMOR_PROFS 3 + NUM_WEAPON_PROFS
/* shields */
#define ITEM_PROF_SHIELDS 9    // shield prof
#define ITEM_PROF_T_SHIELDS 10 // tower shield prof
#define NUM_SHIELD_PROFS 2 + NUM_ARMOR_PROFS
/** Total number of item profs.*/
#define NUM_ITEM_PROFS 11

/* Item materials: used by obj_data.obj_flags.material
 * constants.c = material_name
 */
#define MATERIAL_UNDEFINED 0
#define MATERIAL_COTTON 1
#define MATERIAL_LEATHER 2
#define MATERIAL_GLASS 3
#define MATERIAL_GOLD 4
#define MATERIAL_ORGANIC 5
#define MATERIAL_PAPER 6
#define MATERIAL_STEEL 7
#define MATERIAL_WOOD 8
#define MATERIAL_BONE 9
#define MATERIAL_CRYSTAL 10
#define MATERIAL_ETHER 11
#define MATERIAL_ADAMANTINE 12
#define MATERIAL_MITHRIL 13
#define MATERIAL_IRON 14
#define MATERIAL_COPPER 15
#define MATERIAL_CERAMIC 16
#define MATERIAL_SATIN 17
#define MATERIAL_SILK 18
#define MATERIAL_DRAGONHIDE 19
#define MATERIAL_BURLAP 20
#define MATERIAL_VELVET 21
#define MATERIAL_PLATINUM 22
#define MATERIAL_OBSIDIAN 23
#define MATERIAL_WOOL 24
#define MATERIAL_ONYX 25
#define MATERIAL_IVORY 26
#define MATERIAL_BRASS 27
#define MATERIAL_MARBLE 28
#define MATERIAL_BRONZE 29
#define MATERIAL_PEWTER 30
#define MATERIAL_RUBY 31
#define MATERIAL_SAPPHIRE 32
#define MATERIAL_EMERALD 33
#define MATERIAL_GEMSTONE 34
#define MATERIAL_GRANITE 35
#define MATERIAL_STONE 36
#define MATERIAL_ENERGY 37
#define MATERIAL_HEMP 38
#define MATERIAL_DIAMOND 39
#define MATERIAL_EARTH 40
#define MATERIAL_SILVER 41
#define MATERIAL_ALCHEMAL_SILVER 42
#define MATERIAL_COLD_IRON 43
#define MATERIAL_DARKWOOD 44
#define MATERIAL_DRAGONSCALE 45
#define MATERIAL_DRAGONBONE 46
#define MATERIAL_SEA_IVORY 47
#define MATERIAL_TIN 48
#define MATERIAL_COAL 49
#define MATERIAL_DRAGONMETAL 50
#define MATERIAL_ASH 51
#define MATERIAL_MAPLE 52
#define MATERIAL_MAHAGONY 53
#define MATERIAL_VALENWOOD 54
#define MATERIAL_IRONWOOD 55
#define MATERIAL_LINEN 56
#define MATERIAL_ZINC 57
#define MATERIAL_FLAX 58
#define MATERIAL_DRAGONBLOOD 59

/** Total number of item mats.*/
#define NUM_MATERIALS 60

#define NUM_CRAFT_MATS 38
#define NUM_CRAFT_MOTES 9

#define NUM_CRAFT_GROUPS 9

/* Portal types for the portal object */
#define PORTAL_NORMAL 0
#define PORTAL_RANDOM 1
#define PORTAL_CHECKFLAGS 2
#define PORTAL_CLANHALL 3
/****/
#define NUM_PORTAL_TYPES 4

/* Take/Wear flags: used by obj_data.obj_flags.wear_flags */
#define ITEM_WEAR_TAKE 0        /**< Item can be taken */
#define ITEM_WEAR_FINGER 1      /**< Item can be worn on finger */
#define ITEM_WEAR_NECK 2        /**< Item can be worn around neck */
#define ITEM_WEAR_BODY 3        /**< Item can be worn on body */
#define ITEM_WEAR_HEAD 4        /**< Item can be worn on head */
#define ITEM_WEAR_LEGS 5        /**< Item can be worn on legs */
#define ITEM_WEAR_FEET 6        /**< Item can be worn on feet */
#define ITEM_WEAR_HANDS 7       /**< Item can be worn on hands	*/
#define ITEM_WEAR_ARMS 8        /**< Item can be worn on arms */
#define ITEM_WEAR_SHIELD 9      /**< Item can be used as a shield */
#define ITEM_WEAR_ABOUT 10      /**< Item can be worn about body */
#define ITEM_WEAR_WAIST 11      /**< Item can be worn around waist */
#define ITEM_WEAR_WRIST 12      /**< Item can be worn on wrist */
#define ITEM_WEAR_WIELD 13      /**< Item can be wielded */
#define ITEM_WEAR_HOLD 14       /**< Item can be held */
#define ITEM_WEAR_FACE 15       // item can be worn on face
#define ITEM_WEAR_AMMO_POUCH 16 // item can be used as an ammo pouch
/* unfinished */
#define ITEM_WEAR_EAR 17   // item can be worn on ears
#define ITEM_WEAR_EYES 18  // item can be worn on eyes
#define ITEM_WEAR_BADGE 19 // item can be worn as badge
#define ITEM_WEAR_INSTRUMENT 20
/* Currently unused object wear flags; reserved for compatibility. */
#define ITEM_WEAR_SHOULDERS 21
#define ITEM_WEAR_ANKLE 22
#define ITEM_WEAR_SHEATH 23
#define ITEM_WEAR_CRAFT_SICKLE 24        /* harvesting sickle (gathering) */
#define ITEM_WEAR_CRAFT_AXE 25           /* chopping axe (forestry) */
#define ITEM_WEAR_CRAFT_KNIFE 26         /* skinning knife (hunting, leatherworking) */
#define ITEM_WEAR_CRAFT_PICKAXE 27       /* pickaxe (mining) */
#define ITEM_WEAR_CRAFT_ALCHEMY 28       /* alchemy set (alchemy) */
#define ITEM_WEAR_CRAFT_ARMOR_HAMMER 29  /* armorsmith's hammer (armorsmithing) */
#define ITEM_WEAR_CRAFT_JEWEL_PLIERS 30  /* jewel's pliers (jewelcraft) */
#define ITEM_WEAR_CRAFT_NEEDLE 31        /* sewing needle (tailoring) */
#define ITEM_WEAR_CRAFT_WEAPON_HAMMER 32 /* weaponsmith's hammer (weaponsmithing) */
#define ITEM_WEAR_ON_BACK 33
#define ITEM_WEAR_TAIL 34 /**< Item can be worn on the tail */
/** Total number of item wears */
#define NUM_ITEM_WEARS 35

/* Extra object flags: used by obj_data.obj_flags.extra_flags */
#define ITEM_GLOW 0             /**< Item is glowing */
#define ITEM_HUM 1              /**< Item is humming */
#define ITEM_NORENT 2           /**< Item cannot be rented */
#define ITEM_NODONATE 3         /**< Item cannot be donated */
#define ITEM_NOINVIS 4          /**< Item cannot be made invis	*/
#define ITEM_INVISIBLE 5        /**< Item is invisible */
#define ITEM_MAGIC 6            /**< Item is magical */
#define ITEM_NODROP 7           /**< Item is cursed: can't drop */
#define ITEM_BLESS 8            /**< Item is blessed */
#define ITEM_ANTI_GOOD 9        /**< Not usable by good people	*/
#define ITEM_ANTI_EVIL 10       /**< Not usable by evil people	*/
#define ITEM_ANTI_NEUTRAL 11    /**< Not usable by neutral people */
#define ITEM_ANTI_WIZARD 12     /**< Not usable by wizards */
#define ITEM_ANTI_CLERIC 13     /**< Not usable by clerics */
#define ITEM_ANTI_ROGUE 14      /**< Not usable by rogues */
#define ITEM_ANTI_WARRIOR 15    /**< Not usable by warriors */
#define ITEM_NOSELL 16          /**< Shopkeepers won't touch it */
#define ITEM_QUEST 17           /**< Item is a quest item         */
#define ITEM_ANTI_HUMAN 18      /* Not usable by Humans*/
#define ITEM_ANTI_ELF 19        /* Not usable by Elfs */
#define ITEM_ANTI_DWARF 20      /* Not usable by Dwarf*/
#define ITEM_ANTI_HALF_TROLL 21 /* Not usable by Half Troll */
#define ITEM_ANTI_MONK 22       /**< Not usable by monks */
#define ITEM_ANTI_DRUID 23      // not usable by druid
#define ITEM_MOLD 24
#define ITEM_ANTI_CRYSTAL_DWARF 25 /* Not usable by C Dwarf*/
#define ITEM_ANTI_HALFLING 26      /* Not usable by halfling*/
#define ITEM_ANTI_H_ELF 27         /* Not usable by half elf*/
#define ITEM_ANTI_H_ORC 28         /* Not usable by half orc*/
#define ITEM_ANTI_GNOME 29         /* Not usable by gnome */
#define ITEM_ANTI_BERSERKER 30     /* Not usable by berserker */
#define ITEM_ANTI_TRELUX 31        /* Not usable by trelux */
#define ITEM_ANTI_SORCERER 32
#define ITEM_DECAY 33 /* portal decay */
#define ITEM_ANTI_PALADIN 34
#define ITEM_ANTI_RANGER 35
#define ITEM_ANTI_BARD 36
#define ITEM_ANTI_ARCANA_GOLEM 37
#define ITEM_FLOAT 38
/* unfinished */
#define ITEM_HIDDEN 39    // item is hidden (need to search to find)
#define ITEM_MAGLIGHT 40  // item is continual-lighted
#define ITEM_NOLOCATE 41  // item can not be located via spells
#define ITEM_NOBURN 42    // item can not be disintegrated by spells
#define ITEM_TRANSIENT 43 // item will crumble and fade when dropped
#define ITEM_AUTOPROC 44  // item can be called by proc_update()
/* Flags dealing with special abilities. */
#define ITEM_FLAMING 45 /* Item is ON FIRE! Used to toggle special ability.*/
#define ITEM_FROST 46   /* Item is sheathed in magical FROST! SPECAB toggle. */
#define ITEM_KI_FOCUS 47
#define ITEM_ANTI_WEAPONMASTER 48
/**/
/*more item flags!*/
#define ITEM_ANTI_DROW 49
#define ITEM_MASTERWORK 50
#define ITEM_ANTI_DUERGAR 51
#define ITEM_SEEKING 52
#define ITEM_ADAPTIVE 53
#define ITEM_AGILE 54
#define ITEM_CORROSIVE 55
#define ITEM_DISRUPTION 56
#define ITEM_DEFENDING 57
#define ITEM_VICIOUS 58
#define ITEM_VORPAL 59
#define ITEM_ANTI_LAWFUL 60
#define ITEM_ANTI_CHAOTIC 61
#define ITEM_REQ_WIZARD 62
#define ITEM_REQ_CLERIC 63
#define ITEM_REQ_ROGUE 64
#define ITEM_REQ_WARRIOR 65
#define ITEM_REQ_MONK 66
#define ITEM_REQ_DRUID 67
#define ITEM_REQ_BERSERKER 68
#define ITEM_REQ_SORCERER 69
#define ITEM_REQ_PALADIN 70
#define ITEM_REQ_RANGER 71
#define ITEM_REQ_BARD 72
#define ITEM_REQ_WEAPONMASTER 73
#define ITEM_REQ_ARCANE_ARCHER 74
#define ITEM_REQ_STALWART_DEFENDER 75
#define ITEM_REQ_SHIFTER 76
#define ITEM_REQ_DUELIST 77
#define ITEM_REQ_MYSTIC_THEURGE 78
#define ITEM_REQ_ALCHEMIST 79
#define ITEM_REQ_ARCANE_SHADOW 80
#define ITEM_REQ_SACRED_FIST 81
#define ITEM_REQ_ELDRITCH_KNIGHT 82
#define ITEM_ANTI_ARCANE_ARCHER 83
#define ITEM_ANTI_STALWART_DEFENDER 84
#define ITEM_ANTI_SHIFTER 85
#define ITEM_ANTI_DUELIST 86
#define ITEM_ANTI_MYSTIC_THEURGE 87
#define ITEM_ANTI_ALCHEMIST 88
#define ITEM_ANTI_ARCANE_SHADOW 89
#define ITEM_ANTI_SACRED_FIST 90
#define ITEM_ANTI_ELDRITCH_KNIGHT 91
#define ITEM_SHOCK 92        // for shocking weapons
#define ITEM_ANTI_LICH 93    /* Not usable by lich */
#define ITEM_ANTI_VAMPIRE 94 // Not useable by Lich
#define ITEM_VAMPIRE_ONLY 95 // Only vampires can use
#define ITEM_REQ_WARLOCK 96  // Must be warlock
#define ITEM_ANTI_WARLOCK 97 // no fancy warlocks
#define ITEM_SET_STATS_AT_LOAD 98
#define ITEM_EXTRACT_AFTER_USE 99
#define ITEM_NOSAC 100
#define ITEM_DOWNGRADED 101
#define ITEM_IDENTIFIED 102
#define ITEM_CRAFTED 103
#define ITEM_ONLY_EQUIP_ONE 104
#define ITEM_ONLY_POSSES_ONE 105
#define ITEM_CRAFTING_SMELTER 106
#define ITEM_CRAFTING_LOOM 107
#define ITEM_CRAFTING_FORGE 108
#define ITEM_CRAFTING_ALCHEMY_LAB 109
#define ITEM_CRAFTING_JEWELCRAFTING_STATION 110
#define ITEM_CRAFTING_TANNERY 111
#define ITEM_CRAFTING_CARPENTRY_TABLE 112
#define ITEM_TRAPPED 113            // This object has a trap attached
#define ITEM_ACCOUNT_EXP 114        // item is bought for account exp
#define ITEM_REFORGEABLE 115        // item can be reforged
#define ITEM_ROL_ANTI_GOOD_RACE 116 /* RoL compatibility: barred to good-aligned races */
#define ITEM_ROL_NO_IDENTIFY 117    /* RoL compatibility: resists identification */
#define ITEM_ROL_NO_SUMMON 118      /* RoL compatibility: blocks summoning while worn */
#define ITEM_ROL_NO_SLEEP 119       /* RoL compatibility: protects bearer from sleep */
#define ITEM_ROL_NO_CHARM 120       /* RoL compatibility: protects bearer from charm */
#define ITEM_ROL_TWO_HANDED 121     /* RoL compatibility: always occupies two hands */
#define ITEM_ROL_ANTI_EVIL_RACE 122 /* RoL compatibility: barred to evil-aligned races */
#define ITEM_ROL_WHOLE_BODY 123     /* RoL compatibility: also covers arms and legs */
#define ITEM_ROL_WHOLE_HEAD 124     /* RoL compatibility: also covers face and eyes */
/** Total number of item flags */
#define NUM_ITEM_FLAGS 125

/* homeland-port */
/*
#define ITEM_HIDDEN        (1 << 22)  // item is hidden (need to search to find)
#define ITEM_MAGLIGHT      (1 << 23)  // item is continual-lighted
#define ITEM_NOLOCATE      (1 << 24)  // item can not be located via spells
#define ITEM_NOBURN        (1 << 25)  // item can not be disintegrated by spells
#define ITEM_TRANSIENT     (1 << 26)  // item will crumble and fade when dropped
 */

/* Modifier constants used with obj affects ('A' fields) */
#define APPLY_NONE 0           /**< No effect			*/
#define APPLY_STR 1            /**< Apply to strength		*/
#define APPLY_DEX 2            /**< Apply to dexterity		*/
#define APPLY_INT 3            /**< Apply to intelligence	*/
#define APPLY_WIS 4            /**< Apply to wisdom		*/
#define APPLY_CON 5            /**< Apply to constitution	*/
#define APPLY_CHA 6            /**< Apply to charisma		*/
#define APPLY_CLASS 7          /**< Reserved			*/
#define APPLY_LEVEL 8          /**< Reserved			*/
#define APPLY_AGE 9            /**< Apply to age			*/
#define APPLY_CHAR_WEIGHT 10   /**< Apply to weight		*/
#define APPLY_CHAR_HEIGHT 11   /**< Apply to height		*/
#define APPLY_PSP 12           /**< Apply to max psp		*/
#define APPLY_HIT 13           /**< Apply to max hit points	*/
#define APPLY_MOVE 14          /**< Apply to max move points	*/
#define APPLY_GOLD 15          /**< Reserved			*/
#define APPLY_EXP 16           /**< Reserved			*/
#define APPLY_AC 17            /**< AC (deprecated, used as tags for spells, etc) */
#define APPLY_HITROLL 18       /**< Apply to hitroll		*/
#define APPLY_DAMROLL 19       /**< Apply to damage roll		*/
#define APPLY_SAVING_FORT 20   // save fortitude
#define APPLY_SAVING_REFL 21   // safe reflex
#define APPLY_SAVING_WILL 22   // safe will power
#define APPLY_SAVING_POISON 23 // save poison
#define APPLY_SAVING_DEATH 24  // save death
#define APPLY_SPELL_RES 25     // spell resistance
#define APPLY_SIZE 26          // char size
#define APPLY_AC_NEW 27        // apply to armor class (post conversion)
/* dam_types (resistances/vulnerabilties) */
#define APPLY_RES_FIRE 28 // 1
#define APPLY_RES_COLD 29
#define APPLY_RES_AIR 30
#define APPLY_RES_EARTH 31
#define APPLY_RES_ACID 32 // 5
#define APPLY_RES_HOLY 33
#define APPLY_RES_ELECTRIC 34
#define APPLY_RES_UNHOLY 35
#define APPLY_RES_SLICE 36
#define APPLY_RES_PUNCTURE 37 // 10
#define APPLY_RES_FORCE 38
#define APPLY_RES_SOUND 39
#define APPLY_RES_POISON 40
#define APPLY_RES_DISEASE 41
#define APPLY_RES_NEGATIVE 42 // 15
#define APPLY_RES_ILLUSION 43
#define APPLY_RES_MENTAL 44
#define APPLY_RES_LIGHT 45
#define APPLY_RES_ENERGY 46
#define APPLY_RES_WATER 47 // 20
/* end dam_types, make sure it matches NUM_DAM_TYPES */

#define APPLY_DR 48
#define APPLY_FEAT 49
#define APPLY_SKILL 50
#define APPLY_SPECIAL 51
#define APPLY_POWER_RES 52
#define APPLY_HP_REGEN 53
#define APPLY_MV_REGEN 54
#define APPLY_PSP_REGEN 55
#define APPLY_ENCUMBRANCE 56
#define APPLY_FAST_HEALING 57
#define APPLY_INITIATIVE 58
#define APPLY_ELDRITCH_SHAPE 59
#define APPLY_ELDRITCH_ESSENCE 60
#define APPLY_SPELL_CIRCLE_1 61
#define APPLY_SPELL_CIRCLE_2 62
#define APPLY_SPELL_CIRCLE_3 63
#define APPLY_SPELL_CIRCLE_4 64
#define APPLY_SPELL_CIRCLE_5 65
#define APPLY_SPELL_CIRCLE_6 66
#define APPLY_SPELL_CIRCLE_7 67
#define APPLY_SPELL_CIRCLE_8 68
#define APPLY_SPELL_CIRCLE_9 69
#define APPLY_SPELL_POTENCY 70
#define APPLY_SPELL_DC 71
#define APPLY_SPELL_DURATION 72
#define APPLY_SPELL_PENETRATION 73
#define APPLY_MOVE_SPEED 74 // applies to movement speed percentage


/** Total number of applies */
#define NUM_APPLIES 75

#define APPLY_TYPE_NONE 0
#define APPLY_TYPE_ABILITY 1
#define APPLY_TYPE_RESOURCE 2
#define APPLY_TYPE_ATTACK 3
#define APPLY_TYPE_SAVE 4
#define APPLY_TYPE_SKILL 5
#define APPLY_TYPE_RESIST_MAGIC 6
#define APPLY_TYPE_RESIST_PHYSICAL 7
#define APPLY_TYPE_AC 8
#define APPLY_TYPE_DAMAGE_REDUCTION 9
#define APPLY_TYPE_REGEN 10
#define APPLY_TYPE_SPELL_RESIST 11
#define APPLY_TYPE_SPELL_SLOT 12
#define APPLY_TYPE_SPELL_ENHANCE 13

// maximum number of spells/powers to buff
#define MAX_BUFFS 40

/* Equals the total number of SAVING_* defines in spells.h */
#define NUM_OF_SAVING_THROWS 5

/* Container flags - value[1] */
#define CONT_CLOSEABLE (1 << 0) /**< Container can be closed	*/
#define CONT_PICKPROOF (1 << 1) /**< Container is pickproof	*/
#define CONT_CLOSED (1 << 2)    /**< Container is closed		*/
#define CONT_LOCKED (1 << 3)    /**< Container is locked		*/
#define NUM_CONT_FLAGS 4

/* Some different kind of liquids for use in values of drink containers */
#define LIQ_WATER 0       /**< Liquid type water */
#define LIQ_BEER 1        /**< Liquid type beer */
#define LIQ_WINE 2        /**< Liquid type wine */
#define LIQ_ALE 3         /**< Liquid type ale */
#define LIQ_DARKALE 4     /**< Liquid type darkale */
#define LIQ_WHISKY 5      /**< Liquid type whisky */
#define LIQ_LEMONADE 6    /**< Liquid type lemonade */
#define LIQ_FIREBRT 7     /**< Liquid type firebrt */
#define LIQ_LOCALSPC 8    /**< Liquid type localspc */
#define LIQ_SLIME 9       /**< Liquid type slime */
#define LIQ_MILK 10       /**< Liquid type milk */
#define LIQ_TEA 11        /**< Liquid type tea */
#define LIQ_COFFE 12      /**< Liquid type coffee */
#define LIQ_BLOOD 13      /**< Liquid type blood */
#define LIQ_SALTWATER 14  /**< Liquid type saltwater */
#define LIQ_CLEARWATER 15 /**< Liquid type clearwater */
#define LIQ_JUICE 16      /**< Liquid type juice */
#define LIQ_NECTAR 17     /**< Liquid type nectar */
#define LIQ_AMBROSIA 18   /**< Liquid type ambrosia */
#define LIQ_SILVWINE 19   /**< Liquid type silvanesti wine */
#define LIQ_ELVBLOSS 20   /**< Liquid type elvenblossom */
#define LIQ_HEALREME 21   /**< Liquid type herbal remedy */
#define LIQ_TARBEAN 22    /**< Liquid type tarbean tea */
/** Total number of liquid types */
#define NUM_LIQ_TYPES 23

/* WEAPON and ARMOR defines */

/* Weapon head types */
#define HEAD_TYPE_UNDEFINED 0
#define HEAD_TYPE_BLADE 1
#define HEAD_TYPE_HEAD 2
#define HEAD_TYPE_POINT 3
#define HEAD_TYPE_BOW 4
#define HEAD_TYPE_POUCH 5
#define HEAD_TYPE_CORD 6
#define HEAD_TYPE_MESH 7
#define HEAD_TYPE_CHAIN 8
#define HEAD_TYPE_FIST 9

#define NUM_WEAPON_HEAD_TYPES 10

/* weapon handle types */
#define HANDLE_TYPE_UNDEFINED 0
#define HANDLE_TYPE_SHAFT 1
#define HANDLE_TYPE_HILT 2
#define HANDLE_TYPE_STRAP 3
#define HANDLE_TYPE_STRING 4
#define HANDLE_TYPE_GRIP 5
#define HANDLE_TYPE_HANDLE 6
#define HANDLE_TYPE_GLOVE 7

#define NUM_WEAPON_HANDLE_TYPES 8

/****************************
 WEAPON FLAGS ******
 ****************************/
#define WEAPON_FLAG_SIMPLE (1 << 0)
#define WEAPON_FLAG_MARTIAL (1 << 1)
#define WEAPON_FLAG_EXOTIC (1 << 2)
#define WEAPON_FLAG_RANGED (1 << 3)
#define WEAPON_FLAG_THROWN (1 << 4)
/* Reach: You use a reach weapon to strike opponents 10 feet away, but you can't
 * use it against an adjacent foe. */
#define WEAPON_FLAG_REACH (1 << 5)
#define WEAPON_FLAG_ENTANGLE (1 << 6)
/* Trip*: You can use a trip weapon to make trip attacks. If you are tripped
 * during your own trip attempt, you can drop the weapon to avoid being tripped
 * (*see FAQ/Errata.) */
#define WEAPON_FLAG_TRIP (1 << 7)
/* Double: You can use a double weapon to fight as if fighting with two weapons,
 * but if you do, you incur all the normal attack penalties associated with
 * fighting with two weapons, just as if you were using a one-handed weapon and
 * a light weapon. You can choose to wield one end of a double weapon two-handed,
 * but it cannot be used as a double weapon when wielded in this way-only one
 * end of the weapon can be used in any given round. */
#define WEAPON_FLAG_DOUBLE (1 << 8)
/* Disarm: When you use a disarm weapon, you get a +2 bonus on Combat Maneuver
 * Checks to disarm an enemy. */
#define WEAPON_FLAG_DISARM (1 << 9)
/* Nonlethal: These weapons deal nonlethal damage (see Combat). */
#define WEAPON_FLAG_NONLETHAL (1 << 10)
#define WEAPON_FLAG_SLOW_RELOAD (1 << 11)
#define WEAPON_FLAG_BALANCED (1 << 12)
#define WEAPON_FLAG_CHARGE (1 << 13)
#define WEAPON_FLAG_REPEATING (1 << 14)
#define WEAPON_FLAG_TWO_HANDED (1 << 15)
#define WEAPON_FLAG_LIGHT (1 << 16)
/* Blocking: When you use this weapon to fight defensively, you gain a +1 shield
 * bonus to AC. Source: Ultimate Combat. */
#define WEAPON_FLAG_BLOCKING (1 << 17)
/* Brace: If you use a readied action to set a brace weapon against a charge,
 * you deal double damage on a successful hit against a charging creature
 * (see Combat). */
#define WEAPON_FLAG_BRACING (1 << 18)
/* Deadly: When you use this weapon to deliver a coup de grace, it gains a +4
 * bonus to damage when calculating the DC of the Fortitude saving throw to see
 * whether the target of the coup de grace dies from the attack. The bonus is
 * not added to the actual damage of the coup de grace attack.
 * Source: Ultimate Combat. */
#define WEAPON_FLAG_DEADLY (1 << 19)
/* Distracting: You gain a +2 bonus on Bluff skill checks to feint in combat
 * while wielding this weapon. Source: Ultimate Combat. */
#define WEAPON_FLAG_DISTRACTING (1 << 20)
/* Fragile: Weapons and armor with the fragile quality cannot take the beating
 * that sturdier weapons can. A fragile weapon gains the broken condition if the
 * wielder rolls a natural 1 on an attack roll with the weapon. If a fragile
 * weapon is already broken, the roll of a natural 1 destroys it instead.
 * Masterwork and magical fragile weapons and armor lack these flaws unless
 * otherwise noted in the item description or the special material description.
 * If a weapon gains the broken condition in this way, that weapon is considered
 * to have taken damage equal to half its hit points +1. This damage is repaired
 * either by something that addresses the effect that granted the weapon the
 * broken condition (like quick clear in the case of firearm misfires or the
 * Field Repair feat) or by the repair methods described in the broken condition.
 * When an effect that grants the broken condition is removed, the weapon
 * regains the hit points it lost when the broken condition was applied. Damage
 * done by an attack against a weapon (such as from a sunder combat maneuver)
 * cannot be repaired by an effect that removes the broken condition.
 * Source: Ultimate Combat.*/
#define WEAPON_FLAG_FRAGILE (1 << 21)
/* Grapple: On a successful critical hit with a weapon of this type, you can
 * grapple the target of the attack. The wielder can then attempt a combat
 * maneuver check to grapple his opponent as a free action. This grapple attempt
 * does not provoke an attack of opportunity from the creature you are
 * attempting to grapple if that creature is not threatening you. While you
 * grapple the target with a grappling weapon, you can only move or damage the
 * creature on your turn. You are still considered grappled, though you do not
 * have to be adjacent to the creature to continue the grapple. If you move far
 * enough away to be out of the weapon's reach, you end the grapple with that
 * action. Source: Ultimate Combat. */
#define WEAPON_FLAG_GRAPPLING (1 << 22)
/* Performance: When wielding this weapon, if an attack or combat maneuver made
 * with this weapon prompts a combat performance check, you gain a +2 bonus on
 * that check. See Gladiator Weapons below for more information. */
#define WEAPON_FLAG_PERFORMANCE (1 << 23)
/* ***Strength (#): This feature is usually only applied to ranged weapons (such
 * as composite bows). Some weapons function better in the hands of stronger
 * users. All such weapons are made with a particular Strength rating (that is,
 * each requires a minimum Strength modifier to use with proficiency and this
 * number is included in parenthesis). If your Strength bonus is less than the
 * strength rating of the weapon, you can't effectively use it, so you take a -2
 * penalty on attacks with it. For example, the default (lowest form of)
 * composite longbow requires a Strength modifier of +0 or higher to use with
 * proficiency. A weapon with the Strength feature allows you to add your
 * Strength bonus to damage, up to the maximum bonus indicated for the bow. Each
 * point of Strength bonus granted by the bow adds 100 gp to its cost. If you
 * have a penalty for low Strength, apply it to damage rolls when you use a
 * composite longbow. Editor's Note: The "Strength" weapon feature was 'created'
 * by d20pfsrd.com as a shorthand note to the composite bow mechanics. This is
 * not "Paizo" or "official" content. */
#define WEAPON_FLAG_STRENGTH (1 << 24)
/* Sunder: When you use a sunder weapon, you get a +2 bonus on Combat Maneuver
 * Checks to sunder attempts. */
#define WEAPON_FLAG_SUNDER (1 << 25)

/* ----------------- */
#define NUM_WEAPON_FLAGS 26

/*****/

// weapon families
/* *Monk: A monk weapon can be used by a monk to perform a flurry of blows
 * (*see FAQ/Errata.) */
#define WEAPON_FAMILY_MONK 0
#define WEAPON_FAMILY_LIGHT_BLADE 1
#define WEAPON_FAMILY_SMALL_BLADE WEAPON_FAMILY_LIGHT_BLADE
#define WEAPON_FAMILY_WHIP WEAPON_FAMILY_LIGHT_BLADE
#define WEAPON_FAMILY_HAMMER 2
#define WEAPON_FAMILY_CLUB WEAPON_FAMILY_HAMMER
#define WEAPON_FAMILY_FLAIL WEAPON_FAMILY_HAMMER
#define WEAPON_FAMILY_RANGED 3
#define WEAPON_FAMILY_BOW WEAPON_FAMILY_RANGED
#define WEAPON_FAMILY_CROSSBOW WEAPON_FAMILY_RANGED
#define WEAPON_FAMILY_THROWN WEAPON_FAMILY_RANGED
#define WEAPON_FAMILY_HEAVY_BLADE 4
#define WEAPON_FAMILY_MEDIUM_BLADE WEAPON_FAMILY_HEAVY_BLADE
#define WEAPON_FAMILY_LARGE_BLADE WEAPON_FAMILY_HEAVY_BLADE
#define WEAPON_FAMILY_POLEARM 5
#define WEAPON_FAMILY_SPEAR WEAPON_FAMILY_POLEARM
#define WEAPON_FAMILY_DOUBLE 6
#define WEAPON_FAMILY_AXE 7
#define WEAPON_FAMILY_PICK WEAPON_FAMILY_AXE

#define NUM_WEAPON_FAMILIES 8

/* Armor types */
#define ARMOR_TYPE_NONE 0
#define ARMOR_TYPE_LIGHT 1
#define ARMOR_TYPE_MEDIUM 2
#define ARMOR_TYPE_HEAVY 3
#define ARMOR_TYPE_SHIELD 4
#define ARMOR_TYPE_TOWER_SHIELD 5
#define NUM_ARMOR_TYPES 6
#define MAX_ARMOR_TYPES 4 /* unused, created for oedit though */

/* Armor Types */
#define SPEC_ARMOR_TYPE_UNDEFINED 0
#define SPEC_ARMOR_TYPE_CLOTHING 1
#define SPEC_ARMOR_TYPE_PADDED 2
#define SPEC_ARMOR_TYPE_LEATHER 3
#define SPEC_ARMOR_TYPE_STUDDED_LEATHER 4
#define SPEC_ARMOR_TYPE_LIGHT_CHAIN 5
#define SPEC_ARMOR_TYPE_HIDE 6
#define SPEC_ARMOR_TYPE_SCALE 7
#define SPEC_ARMOR_TYPE_CHAINMAIL 8
#define SPEC_ARMOR_TYPE_PIECEMEAL 9
#define SPEC_ARMOR_TYPE_SPLINT 10
#define SPEC_ARMOR_TYPE_BANDED 11
#define SPEC_ARMOR_TYPE_HALF_PLATE 12
#define SPEC_ARMOR_TYPE_FULL_PLATE 13
/**/
#define SPEC_ARMOR_TYPE_BUCKLER 14
#define SPEC_ARMOR_TYPE_SMALL_SHIELD 15
#define SPEC_ARMOR_TYPE_LARGE_SHIELD 16
#define SPEC_ARMOR_TYPE_TOWER_SHIELD 17

#define NUM_SPEC_ARMOR_SUIT_TYPES 18

/**/
/* this is the extension added by zusuk for piecemeal system */
#define SPEC_ARMOR_TYPE_CLOTHING_HEAD 18
#define SPEC_ARMOR_TYPE_PADDED_HEAD 19
#define SPEC_ARMOR_TYPE_LEATHER_HEAD 20
#define SPEC_ARMOR_TYPE_STUDDED_LEATHER_HEAD 21
#define SPEC_ARMOR_TYPE_LIGHT_CHAIN_HEAD 22
#define SPEC_ARMOR_TYPE_HIDE_HEAD 23
#define SPEC_ARMOR_TYPE_SCALE_HEAD 24
#define SPEC_ARMOR_TYPE_CHAINMAIL_HEAD 25
#define SPEC_ARMOR_TYPE_CHAIN_HEAD 26 /* duplicate :( */
#define SPEC_ARMOR_TYPE_PIECEMEAL_HEAD 27
#define SPEC_ARMOR_TYPE_SPLINT_HEAD 28
#define SPEC_ARMOR_TYPE_BANDED_HEAD 29
#define SPEC_ARMOR_TYPE_HALF_PLATE_HEAD 30
#define SPEC_ARMOR_TYPE_FULL_PLATE_HEAD 31
/**/
#define SPEC_ARMOR_TYPE_CLOTHING_ARMS 32
#define SPEC_ARMOR_TYPE_PADDED_ARMS 33
#define SPEC_ARMOR_TYPE_LEATHER_ARMS 34
#define SPEC_ARMOR_TYPE_STUDDED_LEATHER_ARMS 35
#define SPEC_ARMOR_TYPE_LIGHT_CHAIN_ARMS 36
#define SPEC_ARMOR_TYPE_HIDE_ARMS 37
#define SPEC_ARMOR_TYPE_SCALE_ARMS 38
#define SPEC_ARMOR_TYPE_CHAINMAIL_ARMS 39
#define SPEC_ARMOR_TYPE_PIECEMEAL_ARMS 40
#define SPEC_ARMOR_TYPE_SPLINT_ARMS 41
#define SPEC_ARMOR_TYPE_BANDED_ARMS 42
#define SPEC_ARMOR_TYPE_HALF_PLATE_ARMS 43
#define SPEC_ARMOR_TYPE_FULL_PLATE_ARMS 44
/**/
#define SPEC_ARMOR_TYPE_CLOTHING_LEGS 45
#define SPEC_ARMOR_TYPE_PADDED_LEGS 46
#define SPEC_ARMOR_TYPE_LEATHER_LEGS 47
#define SPEC_ARMOR_TYPE_STUDDED_LEATHER_LEGS 48
#define SPEC_ARMOR_TYPE_LIGHT_CHAIN_LEGS 49
#define SPEC_ARMOR_TYPE_HIDE_LEGS 50
#define SPEC_ARMOR_TYPE_SCALE_LEGS 51
#define SPEC_ARMOR_TYPE_CHAINMAIL_LEGS 52
#define SPEC_ARMOR_TYPE_PIECEMEAL_LEGS 53
#define SPEC_ARMOR_TYPE_SPLINT_LEGS 54
#define SPEC_ARMOR_TYPE_BANDED_LEGS 55
#define SPEC_ARMOR_TYPE_HALF_PLATE_LEGS 56
#define SPEC_ARMOR_TYPE_FULL_PLATE_LEGS 57
/***/
/***/
#define NUM_SPEC_ARMOR_TYPES 58
/***/

/* Weapon Types */
#define WEAPON_TYPE_UNDEFINED 0
#define WEAPON_TYPE_UNARMED 1
/* Simple Weapons */
#define WEAPON_TYPE_DAGGER 2
#define WEAPON_TYPE_LIGHT_MACE 3
#define WEAPON_TYPE_SICKLE 4
#define WEAPON_TYPE_CLUB 5
#define WEAPON_TYPE_HEAVY_MACE 6
#define WEAPON_TYPE_MORNINGSTAR 7
#define WEAPON_TYPE_SHORTSPEAR 8
#define WEAPON_TYPE_LONGSPEAR 9
#define WEAPON_TYPE_QUARTERSTAFF 10
#define WEAPON_TYPE_SPEAR 11
/* Ranged - thrown and crossbows */
#define WEAPON_TYPE_HEAVY_CROSSBOW 12
#define WEAPON_TYPE_LIGHT_CROSSBOW 13
#define WEAPON_TYPE_DART 14
#define WEAPON_TYPE_JAVELIN 15
#define WEAPON_TYPE_SLING 16
/* Martial Weapons */
/* Melee */
#define WEAPON_TYPE_THROWING_AXE 17
#define WEAPON_TYPE_LIGHT_HAMMER 18
#define WEAPON_TYPE_HAND_AXE 19
#define WEAPON_TYPE_KUKRI 20
#define WEAPON_TYPE_LIGHT_PICK 21
#define WEAPON_TYPE_SAP 22
#define WEAPON_TYPE_SHORT_SWORD 23
#define WEAPON_TYPE_BATTLE_AXE 24
#define WEAPON_TYPE_FLAIL 25
#define WEAPON_TYPE_LONG_SWORD 26
#define WEAPON_TYPE_HEAVY_PICK 27
#define WEAPON_TYPE_RAPIER 28
#define WEAPON_TYPE_SCIMITAR 29
#define WEAPON_TYPE_TRIDENT 30
#define WEAPON_TYPE_WARHAMMER 31
#define WEAPON_TYPE_FALCHION 32
#define WEAPON_TYPE_GLAIVE 33
#define WEAPON_TYPE_GREAT_AXE 34
#define WEAPON_TYPE_GREAT_CLUB 35
#define WEAPON_TYPE_HEAVY_FLAIL 36
#define WEAPON_TYPE_GREAT_SWORD 37
#define WEAPON_TYPE_GUISARME 38
#define WEAPON_TYPE_HALBERD 39
#define WEAPON_TYPE_LANCE 40
#define WEAPON_TYPE_RANSEUR 41
#define WEAPON_TYPE_SCYTHE 42
/* Ranged */
#define WEAPON_TYPE_LONG_BOW 43
#define WEAPON_TYPE_SHORT_BOW 44
#define WEAPON_TYPE_COMPOSITE_LONGBOW 45
#define WEAPON_TYPE_COMPOSITE_SHORTBOW 46
/* Exotic Weapons */
/* Melee */
#define WEAPON_TYPE_KAMA 47
#define WEAPON_TYPE_NUNCHAKU 48
#define WEAPON_TYPE_SAI 49
#define WEAPON_TYPE_SIANGHAM 50
#define WEAPON_TYPE_BASTARD_SWORD 51
#define WEAPON_TYPE_DWARVEN_WAR_AXE 52
#define WEAPON_TYPE_WHIP 53
#define WEAPON_TYPE_SPIKED_CHAIN 54
/* Double Weapons */
#define WEAPON_TYPE_DOUBLE_AXE 55
#define WEAPON_TYPE_DIRE_FLAIL 56
#define WEAPON_TYPE_HOOKED_HAMMER 57
#define WEAPON_TYPE_2_BLADED_SWORD 58
#define WEAPON_TYPE_DWARVEN_URGOSH 59
/* Ranged */
#define WEAPON_TYPE_HAND_CROSSBOW 60
#define WEAPON_TYPE_HEAVY_REP_XBOW 61
#define WEAPON_TYPE_LIGHT_REP_XBOW 62
/* Ranged */
#define WEAPON_TYPE_BOLA 63
#define WEAPON_TYPE_NET 64
#define WEAPON_TYPE_SHURIKEN 65
/* dextension of composite bows */
#define WEAPON_TYPE_COMPOSITE_LONGBOW_2 66
#define WEAPON_TYPE_COMPOSITE_LONGBOW_3 67
#define WEAPON_TYPE_COMPOSITE_LONGBOW_4 68
#define WEAPON_TYPE_COMPOSITE_LONGBOW_5 69
#define WEAPON_TYPE_COMPOSITE_SHORTBOW_2 70
#define WEAPON_TYPE_COMPOSITE_SHORTBOW_3 71
#define WEAPON_TYPE_COMPOSITE_SHORTBOW_4 72
#define WEAPON_TYPE_COMPOSITE_SHORTBOW_5 73
#define WEAPON_TYPE_WARMAUL 74
#define WEAPON_TYPE_KHOPESH 75
#define WEAPON_TYPE_KNIFE 76
#define WEAPON_TYPE_HOOPAK 77
#define WEAPON_TYPE_FOOTMANS_LANCE 78
#define WEAPON_TYPE_ATHAME 79
#define WEAPON_TYPE_BLOWGUN 80
// One higher than last above
#define NUM_WEAPON_TYPES 81

/* different ammo types */
#define AMMO_TYPE_UNDEFINED 0
#define AMMO_TYPE_ARROW 1
#define AMMO_TYPE_BOLT 2
#define AMMO_TYPE_STONE 3
#define AMMO_TYPE_DART 4
/**/
#define NUM_AMMO_TYPES 5
/*************************/

/* Weapon damage types, used in the weapon definitions
 * and to give the TYPE of damage done by the weapon.
 * Some weapons give multiple damage types, while only
 * having one damage message. */
#define DAMAGE_TYPE_BLUDGEONING (1 << 0)
#define DAMAGE_TYPE_SLASHING (1 << 1)
#define DAMAGE_TYPE_PIERCING (1 << 2)
#define DAMAGE_TYPE_NONLETHAL (1 << 3)

#define NUM_WEAPON_DAMAGE_TYPES 4

/* attack types - indicates mode of combat */
#define ATTACK_TYPE_PRIMARY 0
#define ATTACK_TYPE_OFFHAND 1
#define ATTACK_TYPE_RANGED 2
#define ATTACK_TYPE_UNARMED 3
#define ATTACK_TYPE_TWOHAND 4 /* doesn't really serve any purpose */
#define ATTACK_TYPE_BOMB_TOSS 5
#define ATTACK_TYPE_PRIMARY_SNEAK 6 // impromptu sneak attack
#define ATTACK_TYPE_OFFHAND_SNEAK 7 // impromptu sneak attack
#define ATTACK_TYPE_PSIONICS 8
#define ATTACK_TYPE_ELDRITCH_BLAST 9
#define ATTACK_TYPE_PRIMARY_EVO_BITE 10
#define ATTACK_TYPE_PRIMARY_EVO_CLAWS 11
#define ATTACK_TYPE_PRIMARY_EVO_HOOVES 12
#define ATTACK_TYPE_PRIMARY_EVO_PINCERS 13
#define ATTACK_TYPE_PRIMARY_EVO_STING 14
#define ATTACK_TYPE_PRIMARY_EVO_TAIL_SLAP 15
#define ATTACK_TYPE_PRIMARY_EVO_TENTACLE 16
#define ATTACK_TYPE_PRIMARY_EVO_WING_BUFFET 17
#define ATTACK_TYPE_PRIMARY_EVO_GORE 18
#define ATTACK_TYPE_PRIMARY_EVO_RAKE 19
#define ATTACK_TYPE_PRIMARY_EVO_REND 20
#define ATTACK_TYPE_PRIMARY_EVO_TRAMPLE 21
#define ATTACK_TYPE_THROWN 22
/* four arms: the second weapon pair (WEAR_WIELD_3/WEAR_WIELD_4/WEAR_WIELD_2H_2) */
#define ATTACK_TYPE_THIRD 23  /* lower primary hand */
#define ATTACK_TYPE_FOURTH 24 /* lower offhand */
/* count of the ATTACK_TYPE_* combat modes above (attack_types[] labels);
 * NUM_ATTACK_TYPES below is the unrelated weapon hit-type count */
#define NUM_COMBAT_ATTACK_TYPES 25

/* Non-persistent runtime intent for attacks that consume a physical projectile. */
#define PROJECTILE_MODE_NONE 0
#define PROJECTILE_MODE_LAUNCHER 1
#define PROJECTILE_MODE_THROWN 2

/* WEAPON ATTACK TYPES - indicates type of attack both
   armed and unarmed attacks are, example: You BITE Bob.
   This use to be located in spells.h but was moved here
   since it is more globally accessed */
#define TYPE_HIT 2300   /* barehand */
#define TYPE_STING 2301 /* pierce */
#define TYPE_WHIP 2302
#define TYPE_SLASH 2303 /* slash */
#define TYPE_BITE 2304
#define TYPE_BLUDGEON 2305 /* bludgeon */
#define TYPE_CRUSH 2306    /* bludgeon */
#define TYPE_POUND 2307    /* bludgeon */
#define TYPE_CLAW 2308
#define TYPE_MAUL 2309
#define TYPE_THRASH 2310
#define TYPE_PIERCE 2311 /* pierce */
#define TYPE_BLAST 2312
#define TYPE_PUNCH 2313   /* barehand */
#define TYPE_STAB 2314    /* pierce */
#define TYPE_SLICE 2315   /* slash */
#define TYPE_THRUST 2316  /* pierce */
#define TYPE_HACK 2317    /* slash */
#define TYPE_RAKE 2318    /* slash? */
#define TYPE_PECK 2319    /* pierce? */
#define TYPE_SMASH 2320   /* bludgeon? */
#define TYPE_TRAMPLE 2321 /* bludgeon? */
#define TYPE_CHARGE 2322  /* pierce? */
#define TYPE_GORE 2323    /* pierce? */
/* don't forget to add to race_list() and all the other places if changed */
/** The total number of attack types */
#define NUM_ATTACK_TYPES 24
#define BOT_WEAPON_TYPES (TYPE_HIT + NUM_ATTACK_TYPES)
#define TOP_ATTACK_TYPES TYPE_HIT
/* True for one of the NUM_ATTACK_TYPES weapon types above: the precondition for
   indexing a table by (type - TYPE_HIT), such as attack_hit_text[]. */
#define IS_WEAPON(type) (((type) >= TOP_ATTACK_TYPES) && ((type) < BOT_WEAPON_TYPES))
#define TYPE_UNDEFINED_WTYPE 0
/* not hard coded, but up to 2350?  check spells.h!! */

/* combat maneuver types*/
#define COMBAT_MANEUVER_TYPE_UNDEFINED 0
#define COMBAT_MANEUVER_TYPE_KNOCKDOWN 1
#define COMBAT_MANEUVER_TYPE_KICK 2
#define COMBAT_MANEUVER_TYPE_DISARM 3
#define COMBAT_MANEUVER_TYPE_GRAPPLE 4
#define COMBAT_MANEUVER_TYPE_REVERSAL 5 /* try to reverse grapple */
#define COMBAT_MANEUVER_TYPE_INIT_GRAPPLE 6
#define COMBAT_MANEUVER_TYPE_PIN 7
#define COMBAT_MANEUVER_TYPE_BITE 8
#define COMBAT_MANEUVER_TYPE_SLAM 9
#define COMBAT_MANEUVER_TYPE_GORE 10

/* Critical hit types */
#define CRIT_X2 0
#define CRIT_X3 1
#define CRIT_X4 2
#define CRIT_X5 3
#define CRIT_X6 4
#define MAX_CRIT_TYPE CRIT_X6

/* Player conditions */
#define DRUNK 0  /**< Player drunk condition */
#define HUNGER 1 /**< Player hunger condition */
#define THIRST 2 /**< Player thirst condition */

/* Sun state for weather_data */
#define SUN_DARK 0  /**< Night time */
#define SUN_RISE 1  /**< Dawn */
#define SUN_LIGHT 2 /**< Day time */
#define SUN_SET 3   /**< Dusk */

/* Sky conditions for weather_data */
#define SKY_CLOUDLESS 0 /**< Weather = No clouds */
#define SKY_CLOUDY 1    /**< Weather = Cloudy */
#define SKY_RAINING 2   /**< Weather = Rain */
#define SKY_LIGHTNING 3 /**< Weather = Lightning storm */

// Spoken Languages
#define LANG_COMMON SKILL_LANG_COMMON - SKILL_LANG_LOW
#define LANG_DRACONIC SKILL_LANG_DRACONIC - SKILL_LANG_LOW
#define LANG_DRUIDIC SKILL_LANG_DRUIDIC - SKILL_LANG_LOW
#define LANG_DWARVEN SKILL_LANG_DWARVEN - SKILL_LANG_LOW
#define LANG_ELVEN SKILL_LANG_ELVEN - SKILL_LANG_LOW
#define LANG_ELVISH LANG_ELVEN
#define LANG_ERGOT SKILL_LANG_ERGOT - SKILL_LANG_LOW
#define LANG_GIANT SKILL_LANG_GIANT - SKILL_LANG_LOW
#define LANG_GNOME SKILL_LANG_GNOME - SKILL_LANG_LOW
#define LANG_GOBLIN SKILL_LANG_GOBLIN - SKILL_LANG_LOW
#define LANG_GULLYTALK SKILL_LANG_GULLYTALK - SKILL_LANG_LOW
#define LANG_HALFLING SKILL_LANG_KENDER - SKILL_LANG_LOW
#define LANG_KENDER SKILL_LANG_KENDER - SKILL_LANG_LOW
#define LANG_MINOTAUR SKILL_LANG_MINOTAUR - SKILL_LANG_LOW
#define LANG_NERAKESE SKILL_LANG_NERAKESE - SKILL_LANG_LOW
#define LANG_OGRE SKILL_LANG_OGRE - SKILL_LANG_LOW
#define LANG_PLAINSFOLK SKILL_LANG_PLAINSFOLK - SKILL_LANG_LOW
#define LANG_SOLAMNIC SKILL_LANG_SOLAMNIC - SKILL_LANG_LOW
#define LANG_SYLVAN SKILL_LANG_SYLVAN - SKILL_LANG_LOW
#define LANG_THIEVES_CANT SKILL_LANG_THIEVES_CANT - SKILL_LANG_LOW
#define LANG_ABANASINIAN SKILL_LANG_ABANASINIAN - SKILL_LANG_LOW
#define LANG_CAMPTALK SKILL_LANG_CAMPTALK - SKILL_LANG_LOW
#define LANG_DARGOI SKILL_LANG_DARGOI - SKILL_LANG_LOW
#define LANG_DARGONESTI SKILL_LANG_DARGONESTI - SKILL_LANG_LOW
#define LANG_DIMERNESTI SKILL_LANG_DIMERNESTI - SKILL_LANG_LOW
#define LANG_KALINESE SKILL_LANG_KALINESE - SKILL_LANG_LOW
#define LANG_KOTHIAN SKILL_LANG_KOTHIAN - SKILL_LANG_LOW
#define LANG_NORDMAARIAN SKILL_LANG_NORDMAARIAN - SKILL_LANG_LOW
#define LANG_SAIFHUM SKILL_LANG_SAIFHUM - SKILL_LANG_LOW
#define LANG_KHUR SKILL_LANG_KHUR - SKILL_LANG_LOW
#define LANG_KHAROLIAN SKILL_LANG_KHAROLIAN - SKILL_LANG_LOW

#define LANG_ASHEN_CANT SKILL_LANG_ASHEN_CANT - SKILL_LANG_LOW
#define LANG_SANCTINE SKILL_LANG_SANCTINE - SKILL_LANG_LOW
#define LANG_ONDUIC SKILL_LANG_ONDUIC - SKILL_LANG_LOW
#define LANG_SELERIC SKILL_LANG_SELERIC - SKILL_LANG_LOW
#define LANG_CARSTANI SKILL_LANG_CARSTANI - SKILL_LANG_LOW
#define LANG_AXTROSI SKILL_LANG_AXTROSI - SKILL_LANG_LOW
#define LANG_HIRI SKILL_LANG_HIRI - SKILL_LANG_LOW
#define LANG_QUECHIAN SKILL_LANG_QUECHIAN - SKILL_LANG_LOW
#define LANG_VAILIC SKILL_LANG_VAILIC - SKILL_LANG_LOW
#define LANG_OORPIC SKILL_LANG_OORPIC - SKILL_LANG_LOW
#define LANG_TAL SKILL_LANG_TAL - SKILL_LANG_LOW
#define LANG_UBDINIC SKILL_LANG_UBDINIC - SKILL_LANG_LOW

#define NUM_LANGUAGES 48

#define NUM_KENDER_BAUBLES 314

// eldritch blast cooldown types
#define ELDRITCH_BLAST_COOLDOWN_NONE 0
#define ELDRITCH_BLAST_COOLDOWN_DRAINING_BLAST 1
#define ELDRITCH_BLAST_COOLDOWN_FRIGHTFUL_BLAST 2
#define ELDRITCH_BLAST_COOLDOWN_BESHADOWED_BLAST 3
#define ELDRITCH_BLAST_COOLDOWN_BRIMSTONE_BLAST 4
#define ELDRITCH_BLAST_COOLDOWN_HELLRIME_BLAST 5
#define ELDRITCH_BLAST_COOLDOWN_BEWITCHING_BLAST 6
#define ELDRITCH_BLAST_COOLDOWN_NOXIOUS_BLAST 7
#define ELDRITCH_BLAST_COOLDOWN_VITRIOLIC_BLAST 8
#define ELDRITCH_BLAST_COOLDOWN_BINDING_BLAST 9
#define ELDRITCH_BLAST_COOLDOWN_UTTERDARK_BLAST 10

#define NUM_ELDRITCH_BLAST_COOLDOWNS 11

/* invention system */
#define MAX_PLAYER_INVENTIONS 10
#define MAX_INVENTION_KEYWORDS 64
#define MAX_INVENTION_SHORTDESC 80
#define MAX_INVENTION_LONGDESC 256
#define MAX_INVENTION_SPELLS 4

/* Staff Ran Event */
#define STAFF_RAN_EVENTS_VAR 300 /* values saved for staff events on player */

/* Rent codes */
#define RENT_UNDEF 0    /**< Character inv save status = undefined */
#define RENT_CRASH 1    /**< Character inv save status = game crash */
#define RENT_RENTED 2   /**< Character inv save status = rented */
#define RENT_CRYO 3     /**< Character inv save status = cryogenics */
#define RENT_FORCED 4   /**< Character inv save status = forced rent */
#define RENT_TIMEDOUT 5 /**< Character inv save status = timed out */

/* Settings for Bit Vectors */
#define RF_ARRAY_MAX 4 /**< # Bytes in Bit vector - Room flags */
#define PM_ARRAY_MAX 4 /**< # Bytes in Bit vector - Act and Player flags */
#define PR_ARRAY_MAX 4 /**< # Bytes in Bit vector - Player Pref Flags */
#define AF_ARRAY_MAX 4 /**< # Bytes in Bit vector - Affect flags */
#define TW_ARRAY_MAX 4 /**< # Bytes in Bit vector - Obj Wear Locations */
#define EF_ARRAY_MAX 4 /**< # Bytes in Bit vector - Obj Extra Flags */
#define ZN_ARRAY_MAX 4 /**< # Bytes in Bit vector - Zone Flags */
#define FT_ARRAY_MAX 4 /**< # Bytes in Bit vector - Feat Flags */

/* other #defined constants */
/* **DO**NOT** blindly change the number of levels in your MUD merely by
 * changing these numbers and without changing the rest of the code to match.
 * Other changes throughout the code are required.  See coding.doc for details.
 *
 * LVL_IMPL should always be the HIGHEST possible immortal level, and
 * LVL_IMMORT should always be the LOWEST immortal level.  The number of
 * mortal levels will always be LVL_IMMORT - 1. */
#define LVL_IMPL 34    /**< Level of Implementors */
#define LVL_GRSTAFF 33 /**< Level of Greater Gods */
#define LVL_STAFF 32   /**< Level of Gods */
#define LVL_IMMORT 31  /**< Level of Immortals */
#define LVL_IMMORTAL LVL_IMMORT

/* this level and lower is classified as newbie */
#define NEWBIE_LEVEL 6
#define LEVEL_NEWBIE NEWBIE_LEVEL

/** Minimum level to build and to run the saveall command */
#define LVL_BUILDER LVL_IMMORT

/** Arbitrary number that won't be in a string */
#define MAGIC_NUMBER (0x06)

/** OPT_USEC determines how many commands will be processed by the MUD per
 * second and how frequently it does socket I/O.  A low setting will cause
 * actions to be executed more frequently but will increase overhead due to
 * more cycling to check.  A high setting (e.g. 1 Hz) may upset your players
 * as actions (such as large speedwalking chains) take longer to be executed.
 * You shouldn't need to adjust this.
 * This will equate to 10 passes per second.
 * @see PASSES_PER_SEC
 * @see RL_SEC
 */
#define OPT_USEC 100000
/** How many heartbeats equate to one real second.
 * @see OPT_USEC
 * @see RL_SEC
 */
#define PASSES_PER_SEC (1000000 / OPT_USEC)
/** Used with other macros to define at how many heartbeats a control loop
 * gets executed. Helps to translate pulse counts to real seconds for
 * human comprehension.
 * @see PASSES_PER_SEC
 */
#define RL_SEC *PASSES_PER_SEC

/** Controls when a zone update will occur, notice changed from stock
 * value of 10 RL_SEC because of the size of our MUD (the dequeue for zone
 * resets was getting way backed up) */
#define PULSE_ZONE (3 RL_SEC)
/** Controls when mobile (NPC) actions and updates will occur. */
#define PULSE_MOBILE (6 RL_SEC)
/** Controls the time between turns of combat. */
#define PULSE_VIOLENCE (6 RL_SEC)

// controls some new luminari calls from comm.c
#define PULSE_LUMINARI (5 RL_SEC)

/* this is for bard songs via the pulse system versus the event system -zusuk */
#define PULSE_VERSE_INTERVAL (11 RL_SEC)

/* controls rate hints are called */
#define PULSE_HINTS (300 RL_SEC)

/** Controls when characters and houses (if implemented) will be autosaved.
 * @see CONFIG_AUTO_SAVE
 */
#define PULSE_AUTOSAVE (60 RL_SEC)
/** Controls when checks are made for idle name and password CON_ states */
#define PULSE_IDLEPWD (30 RL_SEC)
/** Currently unused. */
#define PULSE_SANITY (30 RL_SEC)
/** How often to log # connected sockets and # active players.
 * Currently set for 5 minutes.
 */
#define PULSE_USAGE (5 * 60 RL_SEC)
/** Controls when to save the current ingame MUD time to disk.
 * This should be set >= SECS_PER_MUD_HOUR */
#define PULSE_TIMESAVE (30 * 60 RL_SEC)
// how often to reset the new crafting system harvest materials
#define PULSE_RESET_HARVEST_MATS (30 * 60 RL_SEC)
/* Variables for the output buffering system */
#define MAX_SOCK_BUF (24 * 1024) /**< Size of kernel's sock buf   */
#define MAX_PROMPT_LENGTH 400    /**< Max length of prompt        */
#define GARBAGE_SPACE 32         /**< Space for **OVERFLOW** etc  */
#define SMALL_BUFSIZE 1024       /**< Static output buffer size   */
/** Max amount of output that can be buffered */
#define LARGE_BUFSIZE (MAX_SOCK_BUF - GARBAGE_SPACE - MAX_PROMPT_LENGTH)

/* an arbitrary cap, medium/small in size for text */
#define SMALL_STRING 128
#define MEDIUM_STRING 256
#define LONG_STRING 512
#define LONGER_STRING 1024

#define MAX_STRING_LENGTH 49152          /**< Max length of string, as defined */
#define MAX_INPUT_LENGTH 512             /**< Max length per *line* of input */
#define MAX_RAW_INPUT_LENGTH (12 * 1024) /**< Max size of *raw* input */
#define PLR_DESC_LENGTH 4096             /**< Max length for PC description */
#define MAX_HELP_ENTRY MAX_STRING_LENGTH /**< Max size of help entry */

#define MAX_MESSAGES 512           /**< Max Different attack message types */
#define MAX_NAME_LENGTH 20         /**< Max PC/NPC name length */
#define MAX_PWD_LENGTH 128         /**< Max plaintext password length (abuse control only) */
#define MAX_PWD_HASH_LENGTH 255    /**< Max stored password hash length; matches the column */
#define MAX_TITLE_LENGTH 80        /**< Max PC title length */
#define MAX_IMM_TITLE_LENGTH 20    /**< Max Imm Title Length */
#define MAX_ARCANE_MARK_LENGTH 250 /**< Max stored arcane mark signature length */
#define HOST_LENGTH 40             /**< Max hostname resolution length */
#define MAX_NOTE_LENGTH 4000       /**< Max length of text on a note obj */

#define MAX_SKILLS 4000                 /**< Max number of skills */
#define MAX_SPELLS 2000                 /**< Max number of spells */
#define MAX_ABILITIES 200               /**< Max number of abilities */
#define MAX_TALENTS 128                 /**< Talent rank slots; TALENT_MAX must not exceed it */
#define MAX_AFFECT 32                   /**< Max number of player affections */
#define MAX_OBJ_AFFECT 6                /**< Max object affects */
#define MAX_HELP_KEYWORDS 256           /**< Max length of help keyword string */
#define MAX_COMPLETED_QUESTS 1024       /**< Maximum number of completed quests allowed */
#define MAX_ANGER 100                   /**< Maximum mob anger/frustration as percentage */
#define PLR_BG_LENGTH MAX_STRING_LENGTH /**< Max length for PC background story */
#define PLR_GOALS_LENGTH MAX_STRING_LENGTH
#define PLR_PERSONALITY_LENGTH MAX_STRING_LENGTH
#define PLR_IDEALS_LENGTH MAX_STRING_LENGTH
#define PLR_BONDS_LENGTH MAX_STRING_LENGTH
#define PLR_FLAWS_LENGTH MAX_STRING_LENGTH


#define MAX_INTROS 100
/* this is the value we are sending to act when we want it condensed (condensed combat toggle) -zusuk */
#define ACT_CONDENSE_VALUE -1234

// other MAX_ defines
#define MAX_WEAPON_SPELLS 3
#define MAX_WEAPON_CHANNEL_SPELLS 2
#define MAX_BAB 55 /* zusuk experimentation */
#define NUM_EVOLUTIONS 73

#define MAX_DAM_BONUS 120
#define MAX_AC 60      /* this is now CONFIG_PLAYER_AC_CAP */
#define MAX_CONCEAL 50 // its percentage
#define MAX_DAM_REDUC 25
#define MAX_ENERGY_ABSORB 20
/* NOTE: oasis.h has a maximum value for weapon dice, this is diffrent */
/* 2nd NOTE:  Hard-coded weapon dice caps in db.c */
#define MAX_WEAPON_DAMAGE 24
#define MIN_WEAPON_DAMAGE 2

// maximum number of bags
#define MAX_BAGS 10

/* maximum number of moves a mobile can store for walking paths (patrols) */
#define MAX_PATH 50
#define MAX_MOB_ECHOES 32

/* maximum length for file system paths (NOT related to MAX_PATH for NPC patrols) */
#define MAX_FILEPATH 256

#define MAX_GOLD 2140000000              /**< Maximum possible on hand gold (2.14 Billion) */
#define MAX_BANK 2140000000              /**< Maximum possible in bank gold (2.14 Billion) */
#define MAX_QUEST_POINTS 100000000       /**< Maximum quest point balance (100 Million) */
#define MAX_ACCOUNT_EXPERIENCE 100000000 /**< Maximum account experience (100 Million) */

/** Define the largest set of commands for a trigger.
 * 16k should be plenty and then some. */
#define MAX_CMD_LENGTH 16384

/* Type Definitions */
typedef signed char sbyte;          /**< 1 byte; vals = -127 to 127 */
typedef unsigned char ubyte;        /**< 1 byte; vals = 0 to 255 */
typedef signed short int sh_int;    /**< 2 bytes; vals = -32,768 to 32,767 */
typedef unsigned short int ush_int; /**< 2 bytes; vals = 0 to 65,535 */

#if !defined(CIRCLE_WINDOWS) || defined(LCC_WIN32) /* Hm, sysdep.h? */
typedef signed char byte; /**< Technically 1 signed byte; vals should only = TRUE or FALSE. */
#endif

/* Various virtual (human-reference) number types. */
typedef IDXTYPE room_vnum;   /**< vnum specifically for room */
typedef IDXTYPE obj_vnum;    /**< vnum specifically for object */
typedef IDXTYPE mob_vnum;    /**< vnum specifically for mob (NPC) */
typedef IDXTYPE zone_vnum;   /**< vnum specifically for zone */
typedef IDXTYPE shop_vnum;   /**< vnum specifically for shop */
typedef IDXTYPE trig_vnum;   /**< vnum specifically for triggers */
typedef IDXTYPE qst_vnum;    /**< vnum specifically for quests */
typedef IDXTYPE clan_vnum;   /**< vnum specifically for clans */
typedef IDXTYPE region_vnum; /**< vnum specifically for regions */
typedef IDXTYPE path_vnum;   /**< vnum specifically for paths */

/* Various real (array-reference) number types. */
typedef IDXTYPE room_rnum;   /**< references an instance of a room */
typedef IDXTYPE house_rnum;  /**< references an instance of a house */
typedef IDXTYPE obj_rnum;    /**< references an instance of a obj */
typedef IDXTYPE mob_rnum;    /**< references an instance of a mob (NPC) */
typedef IDXTYPE zone_rnum;   /**< references an instance of a zone */
typedef IDXTYPE shop_rnum;   /**< references an instance of a shop */
typedef IDXTYPE trig_rnum;   /**< references an instance of a trigger */
typedef IDXTYPE qst_rnum;    /**< references an instance of a quest */
typedef IDXTYPE clan_rnum;   /**< references an instance of a clan */
typedef IDXTYPE region_rnum; /**< references an instance of a region */
typedef IDXTYPE path_rnum;   /**< references an instance of a path */

typedef IDXTYPE room_num;
typedef IDXTYPE room_num;
typedef IDXTYPE obj_num;

/** Bitvector type for 32 bit unsigned long bitvectors. 'unsigned long long'
 * will give you at least 64 bits if you have GCC. You'll have to search
 * throughout the code for "bitvector_t" and change them yourself if you'd
 * like this extra flexibility. */
typedef unsigned long int bitvector_t;

/** Extra description: used in objects, mobiles, and rooms. For example,
 * a 'look hair' might pull up an extra description (if available) for
 * the mob, object or room.
 * Multiple extra descriptions on the same object are implemented as a
 * linked list. */
struct extra_descr_data
{
  char *keyword;                 /**< Keyword for look/examine  */
  char *description;             /**< What is shown when this keyword is 'seen' */
  struct extra_descr_data *next; /**< Next description for this mob/obj/room */
};

/* object-related structures */
/**< Number of elements in the object value array. Raising this will provide
 * more configurability per object type, and shouldn't break anything.
 * DO NOT LOWER from the default value of 4. */
#define NUM_OBJ_VAL_POSITIONS 16
/* Same thing, but for Special Abilities for weapons, armor and shields. */
#define NUM_SPECAB_VAL_POSITIONS 4

/* maximum amount of timrs on a single object, imported from homeland */
#define SPEC_TIMER_MAX 4

/** object flags used in obj_data. These represent the instance values for
 * a real object, values that can change during gameplay. */
struct obj_flag_data
{
  int value[NUM_OBJ_VAL_POSITIONS]; /**< Values of the item (see list)    */
  int type_flag;                    /**< Type of item			    */
  int prof_flag;                    // proficiency associated with item
  int level;                        /**< Minimum level to use object	    */
  int wear_flags[TW_ARRAY_MAX];     /**< Where you can wear it, if wearable */
  int extra_flags[EF_ARRAY_MAX];    /**< If it hums, glows, etc.	    */
  int weight;                       /**< Weight of the object */
  int cost;                         /**< Value when sold             */
  int cost_per_day;                 /**< Rent cost per real day */
  int timer;                        /**< Timer for object             */
  int bitvector[AF_ARRAY_MAX];      /**< Affects characters           */
  int bitvector2[AF_ARRAY_MAX];     /**< Affects 2 characters           */
  int i_sort;                       /**< What 'bag' is it sorted into in the inventory? */

  int material; // what material is the item made of?
  int size;     // how big is the object?

  int spec_timer[SPEC_TIMER_MAX]; /* For timed procs - from homeland*/
  int bound_id;                   /* ID of player this item is bound to */
};

/** One apply an object grants to whoever uses it. */
struct obj_affected_type
{
  int location;   /**< Which ability to change (APPLY_XXX) */
  int modifier;   /**< How much it changes by              */
  int bonus_type; /**< What type of bonus is this. */
  int specific;   // for feats and skills
};

/* Persisted in the gear-spell override tag by value. */
enum gear_spell_source
{
  GEAR_SPELL_INHERITED = 0,
  GEAR_SPELL_OVERRIDE = 1,
  GEAR_SPELL_CRAFTED = 2
};

/* For weapon spells. */
struct weapon_spells
{
  int spellnum;  // spellnum weapon will cast
  int level;     // level at which it will cast spellnum
  int percent;   // chance spellnum will fire per round
  int inCombat;  // will spellnum fire only in combat?
  int uses_left; // If it'd a temporary effect, this is the number of uses left
};

/* For special abilities for weapons, armor and 'wonderous items' - Ornir */
struct obj_special_ability
{
  int ability;           /* Which ability does this object have? */
  int level;             /* The 'Caster Level' of the affect. */
  int activation_method; /* Command word, wearing/wielding, Hitting, On Critical, etc. */
  char *command_word; /* Only if the activation_method is ACTTYPE_COMMAND_WORD, NULL otherwise. */
  int value
      [NUM_SPECAB_VAL_POSITIONS]; /* Values for the special ability, see specab.c/specab.h for a list. */

  struct obj_special_ability *next; /* This is a list of abilities. */
};

// Spellbooks
/* maximum # spells in a spellbook */
#define SPELLBOOK_SIZE 200

/* the spellbook struct */
struct obj_spellbook_spell
{
  ush_int spellname; /* Which spell is written */
  ubyte pages;       /* How many pages does it take up */
};

/* for weapons, the poison-data if poison is applied */
struct obj_weapon_poison
{
  int poison;       /* right now this is a spell (i.e. spellnum) */
  int poison_level; /* level to cast above spell */
  int poison_hits;  /* how many times the poison will fire off the weapon */
};

// Supply contract structure for slot-based system
struct supply_contract
{
  int contract_id;
  int contract_type;
  int recipe;
  int variant;
  int quantity;
  int reward;
  int difficulty_modifier;
  char *description;
  char *requirements;
  int time_limit; // in real hours, 0 = no limit
  int reputation_requirement;
  int quality_tier_requirement;
  time_t expiration_time;
};

struct crafting_data_info
{
  // craft info
  int crafting_method;    // crafting method Eg. create, restring, resize, etc.
  int crafting_item_type; // weapon, armor, misc
  int crafting_specific;  // long sword, full plate breastplate, earring
  int skill_type;
  int crafting_recipe;
  int craft_variant;
  int materials[NUM_CRAFT_GROUPS][2]; // 0 = mat type, 1 = mat amount
  int craft_obj_rnum;

  // obj info
  char *keywords;
  char *short_description;
  char *room_description;
  char *ex_description;
  struct obj_flag_data obj_flags;
  struct obj_affected_type affected[MAX_OBJ_AFFECT];
  int motes_required[MAX_OBJ_AFFECT];
  int enhancement;
  int enhancement_motes_required;

  // process info
  int skill_roll;
  int dc;
  int craft_duration;
  int obj_level;
  int level_adjust;

  // refining info
  int refining_materials[3][2];
  int refining_result[2];

  // resize info
  int new_size;
  int resize_mat_type;
  int resize_mat_num;

  // supply order info
  int supply_num_required;
  int supply_contract_type;
  int supply_reputation_points;
  time_t supply_contract_expiration;
  int supply_quality_tier_requirement;
  bool has_supply_order_active; // New field to track active supply orders
  int supply_active_slot;       // Which slot index is currently being worked (-1 if none)

  // supply order slot system
  struct supply_contract supply_slots[5]; // 5 persistent supply order slots
  bool supply_slot_active[5];             // Which slots are occupied
  time_t supply_slot_cooldowns[5];  // Individual cooldowns for each slot (when taken/abandoned)
  time_t supply_slots_last_refresh; // When slots were last refreshed
  time_t supply_slots_next_refresh; // When next refresh is available

  // paid craft training contract (craft/craft_training.c); ability 0 means none
  int training_ability; // craft or harvest ability being trained
  int training_exp;     // experience granted when the contract settles
  time_t training_end;  // wall-clock time the character may return

  // surveying;
  int survey_rooms;

  // instruments
  int instrument_type;
  int instrument_quality;
  int instrument_effectiveness;
  int instrument_breakability;
  int instrument_motes[4];

  // efficient talent saved materials [material_type][amount]
  int efficient_saved_materials[NUM_CRAFT_GROUPS][2];

  // golem crafting info
  int golem_type;                            // GOLEM_TYPE_WOOD, STONE, IRON
  int golem_size;                            // GOLEM_SIZE_SMALL, MEDIUM, LARGE, HUGE
  int golem_materials[NUM_CRAFT_GROUPS][2];  // 0 = mat type, 1 = mat amount for golem
  int golem_motes_required[NUM_CRAFT_MOTES]; // motes needed for golem
};

/* ============================================================================ */
/* Trap System Structures                                                       */
/* ============================================================================ */

/** Trap Data Structure - Attached to rooms or objects */
struct trap_data
{
  int trap_type;              /* TRAP_TYPE_* constant (acid, fire, spike, etc) */
  int severity;               /* TRAP_SEVERITY_* (minor, average, strong, deadly, epic) */
  int trigger_type;           /* TRAP_TRIGGER_* (enter room, open container, etc) */
  int detect_dc;              /* DC for Perception check to detect trap */
  int disarm_dc;              /* DC for Disable Device check to disarm trap */
  int save_dc;                /* DC for saving throw if trap triggers */
  int save_type;              /* TRAP_SAVE_* (none, reflex, fortitude, will) */
  int damage_dice_num;        /* Number of damage dice (e.g., 3 in 3d6) */
  int damage_dice_size;       /* Size of damage dice (e.g., 6 in 3d6) */
  int damage_type;            /* DAM_* type (fire, cold, acid, etc) */
  int special_effect;         /* TRAP_SPECIAL_* effect (paralysis, slow, etc) */
  int special_duration;       /* Duration of special effect in rounds */
  int area_radius;            /* Radius of area effect (0 = single target) */
  int max_targets;            /* Max targets for area effect traps */
  long flags;                 /* TRAP_FLAG_* bitvector */
  int trigger_vnum;           /* For object traps: vnum of triggering object/door */
  int trigger_direction;      /* For door traps: direction of the door */
  int rol_initial_state;      /* Authored RoL enabled state */
  int rol_source_type;        /* Original RoL exit-trap type */
  int rol_minimum_damage;     /* Original flat damage lower bound */
  int rol_maximum_damage;     /* Original flat damage upper bound */
  int rol_hardness;           /* Original detection/disarm hardness */
  int rol_load_percent;       /* Chance to arm at boot/reset */
  char *trap_name;            /* Custom name for the trap (optional) */
  char *trigger_message_char; /* Message to character when trap triggers */
  char *trigger_message_room; /* Message to room when trap triggers */
  struct trap_data *next;     /* For lists of traps in a room */
};

/** The Object structure. */
struct obj_data
{
  obj_rnum item_number;               /**< The unique id of this object instance. */
  room_rnum in_room;                  /**< What room is the object lying in, or -1? */
  uint64_t event_owner_generation;    /**< Process-local timed-event owner generation. */
  uint64_t periodic_event_generation; /**< Periodic-owner incarnation. */

  struct domain_object_holder transfer_source;
  struct domain_object_holder transfer_bag;
  bool transfer_pending;
  bool transfer_extracting;
  bool transfer_disposed;
  /* saved wear position + 1 that the arm count closed during a load, awaiting
   * the retry once every record is in place; 0 when not pending (runtime-only) */
  int limb_restore_slot;

  struct obj_flag_data obj_flags;                    /**< Object information */
  struct obj_affected_type affected[MAX_OBJ_AFFECT]; /**< affects */
  struct obj_weapon_poison weapon_poison;            /* for weapons, applied poison */

  char *name;                              /**< Keyword reference(s) for object. */
  char *description;                       /**< Shown when the object is lying in a room. */
  char *short_description;                 /**< Shown when worn, carried, in a container */
  char *action_description;                /**< Displays when (if) the object is used */
  struct extra_descr_data *ex_description; /**< List of extra descriptions */
  struct char_data *carried_by;            /**< Points to PC/NPC carrying, or NULL */
  struct char_data *worn_by;               /**< Points to PC/NPC wearing, or NULL */
  sh_int worn_on;                          /**< If the object can be worn, where can it be worn? */

  struct obj_data *in_obj;   /**< Points to carrying object, or NULL */
  struct obj_data *contains; /**< List of objects being carried, or NULL */

  long id;                              /**< used by DG triggers - unique id  */
  struct trig_proto_list *proto_script; /**< list of default triggers  */
  struct script_data *script;           /**< script info for the object */

  struct obj_data *next_gitem;    /**< For group loot list   */
  struct obj_data *next_content;  /**< For 'contains' lists   */
  struct obj_data *next;          /**< For the object list */
  bool object_list_member;        /**< Runtime membership in object_list. */
  struct char_data *sitting_here; /**< For furniture, who is sitting in it */

  // weapon spells allow gear to fire off spells intermittently or in combat
  struct weapon_spells wpn_spells[MAX_WEAPON_SPELLS];
  enum gear_spell_source gear_spell_source;

  struct obj_spellbook_spell *sbinfo; /* For spellbook info */

  struct list_data *events; /**< Used for object events */

  struct obj_special_ability *special_abilities; /**< List used to store special abilities */

  long missile_id; // non saving variable to id missiles

  struct weapon_spells channel_spells[MAX_WEAPON_CHANNEL_SPELLS];

  mob_vnum
      mob_recepient; // if this is set, then the object can only be given to a mob with this vnum (or any player)

  bool
      drainKilled; // Used for corpse objects while the killed creature was killed by an energy draining creature (vampire) under the effect of AFFECT_LEVEL_DRAIN
  char *
      char_sdesc; // This is the short desc of the player/mob whose corpse this is, for corpse objs only

  /* Arcane mark imprint */
  char *arcane_mark;

  /* Restring identifier for partial object restrings */
  char *restring_identifier;

  int tinker_bonus;
  int temp_bag_num;

  int activate_spell[5]; // used for spells that the item allows you to use.

  struct obj_data *sheath_primary;   // for wielded or 2H weapon
  struct obj_data *sheath_secondary; // for offhand weapon or shield
  struct obj_data *sheathed_in;      // the sheath holding this object

  /* Trap system - trap attached to this object (container/door) */
  struct trap_data *trap; // Trap on this object

  /* Non-persistent Realms of Luminari runtime state. */
  time_t rol_loot_sweep_at;              /* Next corpse-protection sweep. */
  bool rol_drow_decay_initialized;       /* RoL drow decay event was initialized. */
  bool rol_deaths_head_seed_initialized; /* RoL Death's Head seed event initialized. */

  /* Hash table support for fast rnum lookups */
  struct obj_data *next_in_hash; // Next object in hash bucket
  struct obj_data *prev_in_hash; // Previous object in hash bucket

  /* Runtime-only ITEM_AUTOPROC registry links. */
  struct obj_data *autoproc_next;
  struct obj_data *autoproc_prev;
  bool autoproc_registered;
  struct event_runtime_handle autoproc_event_handle;

  /* Runtime-only mud-hour point-update registry links. */
  struct obj_data *point_update_next;
  struct obj_data *point_update_prev;
  bool point_update_registered;

  /* PERFMON lifecycle attribution; runtime-only and never serialized. */
  int perf_origin_zone_vnum;
  unsigned char perf_create_reason;
};

/** Header block for rent files.
 * DO NOT CHANGE the structure if you are using binary object files
 * and already have a player base and don't want to do a player wipe.
 * If you are using binary player files, feel free to turn the spare
 * variables into something more meaningful, as long as you keep the
 * int datatype.
 * NOTE: This is *not* used with the ascii playerfiles.
 * NOTE 2: This structure appears to be unused in this codebase? */
struct rent_info
{
  int time;
  int rentcode;          /**< How this character rented */
  int net_cost_per_diem; /**< ? Appears to be unused ? */
  int gold;              /**< ? Appears to be unused ? */
  int account;           /**< ? Appears to be unused ? */
  int nitems;            /**< ? Appears to be unused ? */
  int spare0;
  int spare1;
  int spare2;
  int spare3;
  int spare4;
  int spare5;
  int spare6;
  int spare7;
};

/* room-related structures */

/** Direction (north, south, east...) information for rooms. */
struct room_direction_data
{
  char *general_description; /**< Show to char looking in this direction. */

  char *keyword; /**< for interacting (open/close) this direction */

  uint64_t event_identity;          /**< Process-local exit incarnation; never serialized. */
  sh_int /*bitvector_t*/ exit_info; /**< Door, and what type? */
  obj_vnum key;                     /**< Key's vnum (-1 for no key) */
  room_rnum to_room;                /**< Where direction leads, or NOWHERE if not defined */

  /* Extra door flags. */
};

struct tactical_hazard_exposure;

struct raff_node
{
  room_rnum room;           /* location in the world[] array of the room */
  uint64_t source_identity; /* Process-local room-affect source identity. */
  int source_level;
  uint64_t lifetime_round; /* Last accounted world round for this source. */
  bool lifetime_initialized;
  int timer;            /* how many rounds this affection lasts */
  long affection;       /* which affection does this room have */
  int spell;            /* the spell number */
  struct char_data *ch; // caster of this affection
  int dc;               // save dc, if specified
  bool special;         // true if a special affect associated with the room affect applies

  struct raff_node *next;      /* link to the global room-affect list */
  struct raff_node *room_next; /* next affect owned by the same room */
  struct raff_node *room_prev; /* previous affect owned by the same room */
  bool room_registered;        /* linked into its room's owner list */
  struct tactical_hazard_exposure *hazard_exposures;
  size_t hazard_exposure_count;
};

struct spec_binding;
struct spec_effective_binding;

/** The Room Structure. */
struct room_data
{
  room_vnum number;                                    /**< Rooms number (vnum) */
  uint64_t event_owner_generation;                     /**< Runtime room incarnation. */
  uint64_t periodic_event_generation;                  /**< Periodic-owner incarnation. */
  zone_rnum zone;                                      /**< Room zone (for resetting) */
  int coords[2];                                       /**< Room coordinates (for wilderness) */
  bool wilderness_coordinates_set;                     /**< Wilderness coordinates are explicit. */
  int sector_type;                                     /**< sector type (move/hide) */
  int minimum_level;                                   /**< Minimum entry level; <= 0 is open */
  int maximum_level;                                   /**< Maximum entry level; <= 0 is open */
  int room_flags[RF_ARRAY_MAX];                        /**< INDOORS, DARK, etc */
  long room_affections;                                /* bitvector for spells/skills */
  char *name;                                          /**< Room name */
  char *description;                                   /**< Shown when entered, looked at */
  struct extra_descr_data *ex_description;             /**< Additional things to look at */
  struct room_direction_data *dir_option[NUM_OF_DIRS]; /**< Directions */
  byte light;                                          /**< Number of lightsources in room */
  byte globe;                                          /**< Number of darkness sources in room */
  SPECIAL_DECL(*func);               /**< Points to special function attached to room */
  struct spec_binding *spec_binding; /**< Owned authored special-procedure binding */
  struct spec_effective_binding *effective_binding; /**< Owned effective binding history */
  struct trig_proto_list *proto_script;             /**< list of default triggers */
  struct script_data *script;                       /**< script info for the room */
  struct obj_data *contents;                        /**< List of items in room */
  struct char_data *people;                         /**< List of NPCs / PCs in room */

  struct list_data *events;                          // room events
  struct raff_node *affected_head;                   /**< Runtime room-affect owner list. */
  struct room_data *affected_next;                   /**< Runtime affected-room registry link. */
  struct room_data *affected_prev;                   /**< Runtime affected-room registry link. */
  struct event_runtime_handle affected_event_handle; /**< Sole room-affect duration event. */
  size_t affected_count;                             /**< Room-affect nodes owned by this room. */
  bool affected_registered;                          /**< Runtime affected-room registry state. */

  struct moving_room_data *mover;                /*  if it's a moving room       */
  struct event_runtime_handle moving_room_event; /* Live-room deadline, never editor-owned. */

  int harvest_material;
  int harvest_material_amount;

  /* Greyhawk ship system - pointer to ship data if room is a ship */
  struct greyhawk_ship_data *ship;

  /* Trap system - linked list of traps in this room */
  struct trap_data *traps; // Pointer to first trap in room (can have multiple)
};

/* char-related structures */

/** Memory structure used by NPCs to remember specific PCs. */
struct memory_rec_struct
{
  long id;                        /**< The PC id to remember. */
  struct memory_rec_struct *next; /**< Next PC to remember */
};

/** memory_rec_struct typedef */
typedef struct memory_rec_struct memory_rec;

/** This structure is purely intended to be an easy way to transfer and return
 * information about time (real or mudwise). */
struct time_info_data
{
  int hours;   /**< numeric hour */
  int day;     /**< numeric day */
  int month;   /**< numeric month */
  sh_int year; /**< numeric year */
};

/** Player specific time information. */
struct time_data
{
  time_t birth; /**< Represents the PCs birthday, used to calculate age. */
  time_t logon; /**< Time of the last logon, used to calculate time played */
  int played;   /**< This is the total accumulated time played in secs */
};

/* Group Data Struct */
struct group_data
{
  struct char_data *leader;  /**< leader of group >**/
  struct list_data *members; /**< list of members >**/
  int group_flags;           /**< group flags set >**/
  struct obj_data *gitems;   /**< List head for objects in group loot >**/
};

/** The pclean_criteria_data is set up in config.c and used in db.c to determine
 * the conditions which will cause a player character to be deleted from disk
 * if the automagic pwipe system is enabled (see config.c). */
struct pclean_criteria_data
{
  int level; /**< PC level and below to check for deletion */
  int days;  /**< time limit in days, for this level of PC */
};

/** General info used by PC's and NPC's. */
struct char_player_data
{
  char passwd[MAX_PWD_HASH_LENGTH + 1]; /**< PC's password hash */
  char *name;                           /**< PC / NPC name */
  char *short_descr;                    /**< NPC 'actions' */
  char *long_descr;                     /**< PC / NPC look description */
  char *description;                    /**< NPC Extra descriptions */
  char *title;                          /**< PC / NPC title */
  int sex;                              /**< PC / NPC sex */
  int chclass;                          /**< PC / NPC class */
  int level;                            /**< PC / NPC level */
  struct time_data time;                /**< PC AGE in days */
  int weight;                           /**< PC / NPC weight */
  int height;                           /**< PC / NPC height */
  int race;                             // Persistent concrete race ID
  int pc_subrace;                       // SubRace
  char *walkin;                         // NPC (for now) walkin message
  char *walkout;                        // NPC (for now) walkout message
  char *background;                     // Character Backgrounds
  byte exploit_weaknesses;              // has exploit weaknesses taken effect?
  char *eidolon_shortdescription;
  char *eidolon_longdescription;
  char *eidolon_detaildescription;
  bool weaponSpellProc;
  char *imm_title;   // custom title for staff members
  char *goals;       // character role play goals
  char *personality; // character role play personality
  char *ideals;      // character role play ideals
  char *bonds;       // character role play bonds
  char *flaws;       // character role play flaws
};

/** Character abilities. Different instances of this structure are used for
 * both inherent and current ability scores (like when poison affects the
 * player strength). */
struct char_ability_data
{
  int str;   /**< Strength.  */
  int intel; /**< Intelligence */
  int wis;   /**< Wisdom */
  int dex;   /**< Dexterity */
  int con;   /**< Constitution */
  int cha;   /**< Charisma */

  /*unused*/ int str_add; /**< Strength multiplier if str = 18. Usually from 0 to 100 */
};
#define NUM_ABILITY_MODS 6

/* make sure this matches spells.h define */
#define NUM_DAM_TYPES 28

/* Character 'points', or health statistics. (we have points and real_points) */
struct char_point_data
{
  int psp;            /**< Current psp level  */
  int max_psp;        /**< Max psp level */
  int hit;            /**< Curent hit point, or health, level */
  int max_hit;        /**< Max hit point, or health, level */
  int move;           /**< Current move point, or stamina, level */
  int max_move;       /**< Max move point, or stamina, level */
  int armor;          /**< armor class */
  int disguise_armor; /**< disguise armor class bonus */
  int spell_res;      /**< spell resistance */

  int gold;        /**< Current gold carried on character */
  int bank_gold;   /**< Gold the char has in a bank account	*/
  long int exp;    /**< The experience points, or value, of the character. */
  int artisan_exp; /**< Artisan experience points from supply orders */

  int hitroll; /**< Any bonus or penalty to the hit roll */
  int damroll; /**< Any bonus or penalty to the damage roll */

  int size;                                     /**< size */
  int apply_saving_throw[NUM_OF_SAVING_THROWS]; /**< Saving throw (Bonuses) */
  int resistances[NUM_DAM_TYPES];               /**< resistances (dam-types) */

  /* note - if you add something new here, make sure to check
     handler.c reset_char_points() to see if it needs to be added */
};

/** char_special_data_saved: specials which both a PC and an NPC have in
 * common, but which must be saved to the players file for PC's. */
struct char_special_data_saved
{
  int alignment;                  /**< -1000 (evil) to 1000 (good) range. */
  long idnum;                     /**< PC's idnum; -1 for mobiles. */
  int act[PM_ARRAY_MAX];          /**< act flags for NPC's; player flag for PC's */
  int affected_by[AF_ARRAY_MAX];  /**< Bitvector for spells/skills affected by */
  int affected2_by[AF_ARRAY_MAX]; /**< Second bitvector for spells/skills affected by */
  int warding[MAX_WARDING];       // saved warding spells like stoneskin
  int spec_abil[MAX_CLASSES];     // spec abilities (ex. lay on hands)

  struct damage_reduction_type *damage_reduction; /**< Damage Reduction */

  /* disguise system port d20mud */
  sh_int disguise_race;
  sh_int disguise_sex;
  sh_int disguise_dsc1;
  sh_int disguise_dsc2;
  sh_int disguise_adj1;
  sh_int disguise_adj2;
  sh_int disguise_roll;
  sh_int disguise_seen;

  /* Feat data */
  int feats[NUM_FEATS]; /* Feats (value is the number of times each feat is taken) */
  int combat_feats[NUM_CFEATS][FT_ARRAY_MAX]; /* One bitvector array per CFEAT_ type  */
  int school_feats[NUM_SFEATS];               /* One bitvector array per CFEAT_ type  */
  int hp_regen;
  int mv_regen;
  int psp_regen;
  int encumbrance_mod; // This is added to strength only for purposes of calculating encumbrance limits.
  int fast_healing_mod; // This is like hp regen, except it will heal in combat.
  int initiative_mod;   // bonus to initative

  /* Warlock data */
  int eldritch_shape;   // saved shape for eldritch blasts
  int eldritch_essence; // the essence used for eldritch blasts
  int damage_reduction_mod;

  // summoner
  int eidolon_evolutions[NUM_EVOLUTIONS]; //active eidolon evolutions
  int known_evolutions[NUM_EVOLUTIONS];   // known eidolon evolutions
  int eidolon_base_form; // Eidolon base form determines their starting stats and evolutions

  int kapak_healing_cooldown; // number of ticks before able to benefit from kapak healing saliva

  /* Perfect Kill tracking (Rogue Assassin perk) */
  time_t perfect_kill_last_combat; // timestamp of last combat end
  bool perfect_kill_used;          // whether perfect kill was used this combat cycle

  /* Blackguard Brutal Oath favored foe type */
  int blackguard_favored_foe; // race/creature type for Brutal Oath perk
  int psionic_energy_type; // this is the element that will be used when using psionic energy powers
};

/* not saved player data used for condensed combat */
struct condensed_combat_data
{
  /* attacker */
  int num_times_attacking;
  int num_times_hit_targets; /* skills / spells (non melee) */
  int num_times_hit_targets_ranged;
  int num_times_hit_targets_melee;
  int num_times_performed_deathblow;
  int damage_inflicted;

  /* target/victim */
  int num_times_others_attack_you;
  int num_times_shieldblock;
  int num_times_parry;
  int num_times_glance;
  int num_times_dodge;
  int num_times_hit_by_others;
  int num_times_hit_by_others_ranged;
  int num_times_hit_by_others_melee;
  int damage_received;

  int num_targets_hit_by_your_spells;
  int num_times_hit_by_spell;
};

/** The second weapon pair's attack candidates (three arms and up): which
 * exist, and the counters their penalties and chances come from. */
struct second_pair_plan
{
  bool third;       /**< Third-hand candidates exist */
  bool dual;        /**< Fourth-hand candidates exist */
  bool hasted;      /**< The haste candidate exists */
  bool improved;    /**< Improved two-weapon fourth-hand candidate */
  bool greater;     /**< Greater two-weapon fourth-hand candidate */
  bool epic;        /**< Epic two-weapon fourth-hand candidate */
  int chance;       /**< Mirror chance, percent */
  int base_penalty; /**< The routine's opening attack penalty */
  int bonus;        /**< Bonus (BAB, flurry) candidates */
  int max_bab;      /**< Attacks still at full BAB */
};

/** One combat round's attack plan.  The round's first attack routine draws
 * the extra-attack procs and lists the second pair's candidates, and phases 2
 * and 3 replay both, so an attack's ordinal, and with it its phase, never
 * changes within the round. */
struct attack_round_plan
{
  bool drawn;                          /**< Drawn for the current round */
  bool extra_flurry;                   /**< Flurry Focus extra flurry attack */
  bool air_embodiment;                 /**< Air Embodiment extra attack */
  bool ww_two_weapon;                  /**< Wilderness Warrior off-hand proc */
  bool greater_ww_two_weapon;          /**< Greater Wilderness Warrior off-hand proc */
  bool second_pair_numbered;           /**< second_pair and its first ordinal are set */
  int second_pair_first_ordinal;       /**< Ordinal before the first second-pair candidate */
  struct second_pair_plan second_pair; /**< The round's second-pair candidates */
};

/** Special playing constants shared by PCs and NPCs which aren't in pfile */
struct char_special_data
{
  /* combat related */
  int initiative;                 /* What is this char's initiative score? */
  struct char_data *fighting;     /**< Target of fight; else NULL */
  struct char_data *hunting;      /**< Target of NPC hunt; else NULL */
  int totalDefense;               /* how many totaldefense attempts left in the round */
  struct char_data *guarding;     /* target for 'guard' ability */
  struct char_data *shadowing;    /* target being tailed by the 'shadow' feat */
  struct char_data *accompanying; /* lead performer joined by the 'accompany' feat */
  byte projectile_mode;           /* none, launcher, or explicitly thrown weapon */
  obj_vnum thrown_anchor_vnum;    /* prototype of the wielded thrown weapon */
  int thrown_anchor_wear_slot;    /* equipment slot used to validate the anchor */
  bool blasting;                  /* is char eldritch blasting? */
  int mounted_blocks_left;        /* how many mounted combat blocks left in the round */
  int deflect_arrows_left;        /* deflect arrows left */
  struct condensed_combat_data *condensed_combat; /* condensed combat struct */


  /* Mode Data */
  int mode_value; /* Bonus/penalty for power attack and combat expertise. */

  /* Combat related, reset each combat round. We do not use events for these because
     * the timing needs to be perfect - They should be reset in accordance with the
     * initiation of auto-attacks in each round. */
  int attacks_of_opportunity; /* The number of AOO performed this round. */

  /* furniture */
  struct obj_data *furniture;          /**< Object being sat on/in; else NULL */
  struct char_data *next_in_furniture; /**< Next person sitting, else NULL */

  /* mounts */
  struct char_data *riding;    /* Who are they riding? */
  struct char_data *ridden_by; /* Who is riding them? */

  /* carrying */
  int carry_weight; /**< Carried weight */
  int carry_items;  /**< Number of items carried */

  /** casting (time) **/
  bool isCasting;               // casting or not
  int castingTime;              // casting time (remaining)
  int castingTimeMax;           // original casting time (for progress calc)
  int castingSpellnum;          // spell casting
  int summon_choice_spell;      /* Spell owning the pending pet choice. */
  int summon_choice;            /* Zero is random; otherwise a validated choice. */
  int castingMetamagic;         // spell metamagic
  int castingClass;             // spell casting class
  struct char_data *castingTCH; // target char of spell
  struct obj_data *castingTOBJ; // target obj of spell

  int performance_vars[MAX_PERFORMANCE_VARS]; /* bardic performance variables */
  long performance_source_id;                 /* runtime owner for performance affects */
  unsigned long crescendo_cast_serial;        /* current Crescendo spell invocation */
  unsigned long crescendo_last_cast_serial;   /* last Crescendo invocation received */
  int affect_batch_depth;                     /* nested deferred affect MSDP updates */
  bool affect_batch_dirty;                    /* affect state changed in current batch */


  /* mob feats (npc's and pc wildshaped) */
  byte mob_feats[MAX_FEATS]; /* Feats (booleans and counters)  */

  /* miscellaneous */
  int is_preparing[NUM_CASTERS];    // memorization
  int preparing_state[NUM_CLASSES]; /* spell preparation */
  byte position;                    /**< Standing, fighting, sleeping, etc. */
  int timer;                        /**< Timer for update */

  int weather; /**< The current weather this player is affected by. */

  struct queue_type *action_queue; /**< Action command queue */
  struct queue_type *attack_queue; /**< Attack action queue */

  struct char_special_data_saved saved; /**< Constants saved for PCs. */

  struct char_data *grapple_target;   /**< Target of grapple attempt; else NULL */
  struct char_data *grapple_attacker; /**< Who is grappling me?; else NULL */

  bool energy_retort_used; // used with energy retort ability, which only fires once per round.

  struct attack_round_plan attack_round; /**< Cleared when a round's phase 1 begins */

  bool autodoor_message; // used for message handling in autodoor

  bool
      drainKilled; // true if killed by an energy draining creature (like a vampire), while under the effect of AFFECT_LEVEL_DRAIN

  bool
      banishing_blade_procced_this_round; // has the creature had a banishing blade affect attempted against him this round?

  bool quick_chant; // true if under the effect of quick chant
  bool quick_mind;  // true if under the effect of quick mind

  struct list_data *repulse_blacklist; // characters who can't attack through repulse
  struct list_data *repulse_whitelist; // characters who are able to attack through repulse

  /* Warlock data */
  int eldritch_shape; // saved shape for eldritch blasts
  int daze_cooldown;  // once a character is dazed, we'll give them temporary immunity

  int consecutive_hits; // increases each time a melee attack hits, resets to zero on a miss.
  int has_been_pushed; // If they have been pushed, this is the cooldown until they can be pushed again
  int sickening_aura_timer; // When this timer is active, the creature is not susceptible to sickening aura
  int frightful_presence_timer; // When this timer is active, the creature is not susceptible to frightful presence
  int temporary_eidolon_evolutions
      [NUM_EVOLUTIONS]; // temporary eidolon evolutions , such as with merge forms ability

  bool
      has_borrow_been_attempted; // if true, the mob can no longer be 'borrowed' from (kender ability)
  int which_treasure_message;    // when we want to use a custom message for random treasure
  int swindle_cooldown;
  int entertain_cooldown;
  int tribute_cooldown;
  int extortion_cooldown;

  int acid_arrow_level;

  byte recently_kicked;
  byte recently_slammed;

  bool
      deathless_touch; // when killing a victim with deathless touch, the necromancer will give bonus stats on his next animate dead or greater animation spell

  bool
      has_performed_demoralizing_strike; // this ensures the combatant can only do a demoralizing strike once per round.

  bool perfect_kill_active; // temporary flag set when Perfect Kill is triggered for this attack

  /* Raging Defender flags - set when hit by crit/sneak, checked in DR calculation */
  bool hit_by_critical;     // temporary flag set when struck by a critical hit
  bool hit_by_sneak_attack; // temporary flag set when struck by a sneak attack

  /* Blackguard Resilient Corruption stacks */
  int blackguard_corruption_stacks; // stacking DR bonus, max 5, resets out of combat

  int terror_cooldown;

  byte foretell_uses;
  bool
      not_commanded_to_cast; // This is set in the mobact.c file to prevent players from using the order command on charmees to use psionic powers

  // warlock blast essence cooldowns
  int eldritch_blast_cooldowns[NUM_ELDRITCH_BLAST_COOLDOWNS];

  bool is_charmie;
  int sage_mob_vnum;

  bool post_combat_messages;
  int post_combat_exp;
  int post_combat_gold;
  int post_combat_account_exp;
};

/* old memorization struct */
struct old_spell_data
{
  int spell;     /* spellnum of this spell in the collection */
  int metamagic; /* Bitvector of metamagic affecting this spell. */
  int prep_time; /* time to prepare */
};
/**/

/***/

/* known spells list */
struct known_spell_data
{
  int spell;     /* spellnum of this spell in the collection */
  int metamagic; /* Bitvector of metamagic affecting this spell. */
  int prep_time; /* Remaining time for preparing this spell. */
  int domain;    /* domain info */

  struct known_spell_data *next; /*linked-list*/
};

/* spell parapation, collection data */
struct prep_collection_spell_data
{
  int spell;     /* spellnum of this spell in the collection */
  int metamagic; /* Bitvector of metamagic affecting this spell. */
  int prep_time; /* Remaining time for preparing this spell. */
  int domain;    /* domain info */

  struct prep_collection_spell_data *next; /*linked-list*/
};

/* innate magic preparation data */
struct innate_magic_data
{
  int circle;    /* circle in the collection */
  int metamagic; /* Bitvector of metamagic affecting this spell. */
  int prep_time; /* Remaining time for preparing this spell. */
  int domain;    /* domain info */

  struct innate_magic_data *next; /*linked-list*/
};
/***/

/* Perks System Structures */

/** Stage progression tracking - holds XP progress within a level */
struct stage_data
{
  int current_stage;     /* Current stage (1-4 for stages, 4 = ready to level) */
  int stage_exp;         /* Experience points within current stage */
  int exp_to_next_stage; /* XP needed to reach next stage (25% of level XP) */
};

/** Perk definition - describes a perk's properties */
struct perk_data
{
  int id;                    /* Unique perk identifier */
  char *name;                /* Perk name */
  char *description;         /* Perk description */
  int associated_class;      /* Which class this perk belongs to */
  int perk_category;         /* Which perk tree/category (e.g., PERK_CATEGORY_WEAPON_SPECIALIST) */
  int cost;                  /* Perk point cost to purchase */
  int max_rank;              /* Maximum times this perk can be taken */
  int prerequisite_perk;     /* Perk ID required before this one (-1 if none) */
  int prerequisite_rank;     /* Rank of prerequisite required */
  int effect_type;           /* Type of effect (PERK_EFFECT_*) */
  int effect_value;          /* Magnitude of effect per rank */
  int effect_modifier;       /* Additional modifier (skill num, save type, etc) */
  char *special_description; /* For PERK_EFFECT_SPECIAL, describe what it does */
  bool toggleable;           /* Can this perk be toggled on/off? */
};

/** Character's acquired perk - tracks which perks a PC has and their ranks */
struct char_perk_data
{
  int perk_id;      /* Which perk this is */
  int perk_class;   /* Which class granted this perk */
  int current_rank; /* Current rank in this perk */

  struct char_perk_data *next; /* Linked list of character's perks */
};

/***/

/* Phase 4.5: Material storage structure for wilderness harvesting */
/* Maximum materials a player can store - reasonable limit */
#define MAX_STORED_MATERIALS 100

/* Quality level constants for clarity */
#define MATERIAL_QUALITY_POOR 1
#define MATERIAL_QUALITY_COMMON 2
#define MATERIAL_QUALITY_UNCOMMON 3
#define MATERIAL_QUALITY_RARE 4
#define MATERIAL_QUALITY_LEGENDARY 5

struct material_storage
{
  int category; /* Resource category (RESOURCE_HERBS, etc) */
  int subtype;  /* Specific material (HERB_MARJORAM, etc) */
  int quality;  /* Quality level (1-5) */
  int quantity; /* Amount stored */
};

struct player_invention
{
  char keywords[MAX_INVENTION_KEYWORDS];
  char short_description[MAX_INVENTION_SHORTDESC];
  char long_description[MAX_INVENTION_LONGDESC];
  int spell_effects[MAX_INVENTION_SPELLS]; /* spell vnums or IDs */
  int spell_levels
      [MAX_INVENTION_SPELLS]; /* chosen class spell level for each effect (1-7), 0 = unspecified */
  int num_spells;
  int duration;
  int reliability;
  int uses;                /* Number of times this device has been used */
  time_t cooldown_expires; /* Individual device cooldown timestamp */
  int dc_penalty;          /* +2 DC penalty per failed out-of-charges attempt */
  bool broken;             /* Device is broken and cannot be used */
};

struct player_special_data_saved
{
  int skills[MAX_SKILLS + 1];         // saved skills
  int spells[MAX_SPELLS];             // saved spells, should be MAX_SPELLS + 1 from spells.h
  ubyte abilities[MAX_ABILITIES + 1]; // abilities

  /* Feats */
  byte feat_points;                         /* How many general feats you can take  */
  byte epic_feat_points;                    /* How many epic feats you can take */
  byte class_feat_points[NUM_CLASSES];      /* How many class feats you can take  */
  byte epic_class_feat_points[NUM_CLASSES]; /* How many epic class feats    */

  /* Talent system (crafting / harvesting) */
  int talent_points; /* Unspent crafting talent points */
  /* New rank-based talent storage; index by talent id. 0 = not learned. */
  ubyte talent_ranks[MAX_TALENTS];
  /* Legacy bitset kept for backwards-compat load. No longer used by game logic. */
  unsigned int talents_bits[2]; /* [DEPRECATED] Bitset for up to 64 talents */

  bool skill_focus[MAX_ABILITIES + 1][NUM_SKFEATS]; /* Data for FEAT_SKILL_FOCUS */

  ubyte morphed;                    // polymorphed and form
  int class_level[MAX_CLASSES];     // multi class
  int spells_to_learn;              // prac sessions left
  int abilities_to_learn;           // training sessiosn left
  ubyte boosts;                     // stat boosts left
  ubyte favored_enemy[MAX_ENEMIES]; // list of ranger favored enemies

  /* old spell prep system, can be removed */
  struct old_spell_data prep_queue[MAX_MEM][NUM_CASTERS];
  struct old_spell_data collection[MAX_MEM][NUM_CASTERS];

  /* new system for spell preparation */
  struct prep_collection_spell_data *preparation_queue[NUM_CLASSES];
  struct prep_collection_spell_data *spell_collection[NUM_CLASSES];
  struct innate_magic_data *innate_magic_queue[NUM_CLASSES];
  struct known_spell_data *known_spells[NUM_CLASSES];

  byte church; // homeland-port, currently unused

  /* schools / domains */
  byte domain_1;            /* cleric domains */
  byte domain_2;            /* cleric domains */
  byte specialty_school;    /* wizard specialty */
  byte restricted_school_1; /* restricted school */
  byte restricted_school_2; /* restricted school */

  /* preferred caster classs, used for prestige classes such as arcane archer */
  byte preferred_arcane;
  byte preferred_divine;

  int wimp_level;                        /**< Below this # of hit points, flee! */
  byte freeze_level;                     /**< Level of god who froze char, if any */
  sh_int invis_level;                    /**< level of invisibility */
  room_vnum load_room;                   /**< Which room to load PC into */
  int pref[PR_ARRAY_MAX];                /**< preference flags */
  ubyte bad_pws;                         /**< number of bad login attempts */
  sbyte conditions[3];                   /**< Drunk, hunger, and thirst */
  struct txt_block *comm_hist[NUM_HIST]; /**< Communication history */
  struct txt_block *todo_list;           /* Player's todo list */
  ubyte page_length;                     /**< Max number of rows of text to send at once */
  ubyte screen_width;                    /**< How wide the display page is */
  int olc_zone;                          /**< Current olc permissions */

  /* clan system */
  int clanpoints; /**< Clan points may be spent in a clanhall */
  clan_vnum clan; /**< The clan number to which the player belongs     */
  int clanrank;   /**< The player's rank within their clan (1=highest) */

/* autoquest */
#define MAX_CURRENT_QUESTS 3
  int questpoints;                       // quest points earned
  qst_vnum *completed_quests;            /**< Quests completed              */
  int num_completed_quests;              /**< Number completed              */
  int current_quest[MAX_CURRENT_QUESTS]; /**< vnums of current quests         */
  int quest_time[MAX_CURRENT_QUESTS];    /**< time left on current quest    */
  int quest_counter[MAX_CURRENT_QUESTS]; /**< Count of targets left to get  */
  int failed_dialogue_quests[100];

  /* auto crafting quest */
  unsigned int autocquest_vnum; // vnum of crafting quest item
  char *autocquest_desc;        // description of crafting quest item
  ubyte autocquest_material;    // material used for crafting quest
  ubyte autocquest_makenum;     // how many more objects to finish quest
  ubyte autocquest_qp;          // quest point reward for quest
  unsigned int autocquest_exp;  // exp reward for quest
  unsigned int autocquest_gold; // gold reward for quest

  time_t lastmotd; /**< Last time player read motd */
  time_t lastnews; /**< Last time player read news */

  char *account_name; // The account stored with this character.

  int sorcerer_bloodline_subtype; // if the sorcerer bloodline has a subtype (ie. draconic)
  int new_arcana_circles[4];
  int mail_days;

  /* alchemists */
  int discoveries[NUM_ALC_DISCOVERIES];
  int bombs[MAX_BOMBS_ALLOWED];
  int grand_discovery;
  int cluster_bomb_iterations; /* Temporary tracker for cluster bomb hits (not saved) */

  /* template system */
  ubyte template;
  int premade_build;

  int high_elf_cantrip; // the cantrip selected that high elves can cast at will.  Set in study menu

  int racial_magic[3];
  int racial_cooldown[3];
  int primordial_magic[3];
  int primordial_cooldown[3];
  int dragonborn_draconic_ancestry;

  /* factional mission system */
  int current_mission;
  long mission_credits;
  long mission_standing;
  int mission_faction;
  long mission_reputation;
  long mission_experience;
  int mission_difficulty;
  long faction_standing[NUM_FACTIONS + 1];
  long faction_standing_spent[NUM_FACTIONS + 1];
  bool mission_decline;
  int mission_rand_name;
  bool mission_complete;
  int mission_cooldown;
  room_rnum current_mission_room;
  int faction;

  bool quit_survey_completed; /* Has the quit feedback prompt been answered? */

  /* staff event variables */
  int staff_ran_events[STAFF_RAN_EVENTS_VAR];

  // set true if ability scores have been set in study
  bool have_stats_been_set_study;

  int pixie_dust_uses;
  int pixie_dust_timer;
  int efreeti_magic_uses;
  int efreeti_magic_timer;
  int dragon_magic_uses;
  int dragon_magic_timer;
  int laughing_touch_uses;
  int laughing_touch_timer;
  int fleeting_glance_uses;
  int fleeting_glance_timer;
  int fey_shadow_walk_uses;
  int fey_shadow_walk_timer;
  int grave_touch_uses;
  int grave_touch_timer;
  int grasp_of_the_dead_uses;
  int grasp_of_the_dead_timer;
  int incorporeal_form_uses;
  int incorporeal_form_timer;

  int potions[MAX_SPELLS]; // used in new consumables system store/unstore/quaff
  int scrolls[MAX_SPELLS]; // used in new consumables system store/unstore/recite
  int wands[MAX_SPELLS];   // used in new consumables system store/unstore/use
  int staves[MAX_SPELLS];  // used in new consumables system store/unstore/use

  int holy_weapon_type; // type of weapon to use withn holy weapon spell, also known as holy sword spell
  int paladin_mercies[NUM_PALADIN_MERCIES];           // stores a paladin's mercies known
  int blackguard_cruelties[NUM_BLACKGUARD_CRUELTIES]; // stores a blackguard's mercies known
  int active_fiendish_boons;                          // active fiendish boons by blackguard
  int channel_energy_type;            // neutral clerics must decide either positive or negative
  int deity;                          // what deity does the person follow?
  int languages_known[NUM_LANGUAGES]; // languages known by the character
  int speaking;                       // language currently being spoken, defaults to common
  int region;                         // the region in which a human hails from.  Used for languages

  // used for the character short description system
  int sdesc_descriptor_1;
  int sdesc_descriptor_2;
  int sdesc_adjective_1;
  int sdesc_adjective_2;

  byte judgement_enabled[NUM_INQ_JUDGEMENTS]; // which inquisitor judgements are active
  int bane_enemy_type;   // which type of enemy the inquisitor's bane effect with target
  byte slayer_judgement; // which judgement is using the slayer bonus

  int inq_favored_terrain; /* selected favored terrain type (-1 = none) [LEGACY - use favored_terrains] */
  time_t inq_favored_terrain_reset; /* real-time timestamp when terrain can be changed again */
  sbyte favored_terrains
      [MAX_ENEMIES]; /* array of favored terrain types for Terrain Mastery perk (-1 = not selected) */

  int setcloak_timer; // used for setting stats on vampire cloaks.

  int time_since_last_feeding; // how long since the vampire last fed on blood

  int buff_abilities
      [MAX_BUFFS]
      [2]; // This is used with the buff command to simplify the process of buffing by casters

  bool new_race_stats; // For use with racefix command.

  int call_eidolon_cooldown; // When this cooldown is active, the summoner cannot call their eidolon
  int merge_forms_timer;     // How long the merge forms process lasts
  char *bag_names[MAX_BAGS + 1]; // nicknames for the characters' bags
  int fixed_bab; // This is the character's final bab which is set upon reaching lvl 20 and determines # of attacks per round
  bool vital_strike;            /* if we're using vital strike */
  int necromancer_bonus_levels; // 1 for arcane, 2 for divine
  int fight_to_the_death_cooldown;
  int dragon_bond_type;
  int dragon_rider_dragon_type;
  int background_type;
  bool background_effects_applied;
  int creation_stage;

  int hometown;

  int forage_cooldown;
  int retainer_cooldown;
  int scrounge_cooldown;
  int spiritual_weapon_cooldown; // Battle Cleric perk: 5 minute cooldown for free spiritual weapon casting
  int irresistible_magic_cooldown; // Wizard Controller perk: 5 minute cooldown for auto-success spell
  int quick_cast_cooldown;    // Versatile Caster perk: 5 minute cooldown for free quicken metamagic
  int spell_recall_cooldown;  // Versatile Caster perk: daily cooldown for restoring a spell slot
  int deathless_frenzy_timer; // Berserker Occult Slayer perk: 5 minute cooldown for Deathless Frenzy

  /* Domain Master perk bonus spell slot tracking */
  int bonus_domain_slots_used;  // Tracks used bonus domain spell slots
  int bonus_domain_regen_timer; // Timer for domain slot regeneration (ticks until next regen)
  int bonus_slots_used;         // Tracks used bonus any-level spell slots
  int bonus_slots_regen_timer;  // Timer for any-level slot regeneration (ticks until next regen)

  int character_age;
  bool character_age_saved;

  room_vnum last_room;

  char *intro_list[MAX_INTROS]; // Stores names of characters known

  struct crafting_data_info craft_data; // New crafting system info

  int craft_mats_owned[NUM_CRAFT_MATS];
  int craft_motes_owned[NUM_CRAFT_MOTES];
  /* Highest crafting consolidation migration stage applied (CrMg); outside the resettable
   * project state so a project reset or respec cannot repeat a conversion. */
  int craft_migration_version;

  /* Arcane mark personalization */
  char *arcane_mark; /**< Stored arcane mark string */

  /* Phase 4.5: Material subtype storage system */
  /* Stores wilderness materials with (category, subtype, quality) structure */
  int stored_material_count; /* Number of different materials stored */
  struct material_storage stored_materials[MAX_STORED_MATERIALS]; /* Material storage array */
  int ability_exp[MAX_ABILITIES + 1];                             // abilities

  int new_supply_num_made;
  int new_supply_cooldown;

  /* Score display preferences */
  ubyte score_display_width; /**< Preferred score display width (80, 120, 160) */
  byte
      score_color_theme; /**< Color theme preference (0=enhanced, 1=classic, 2=minimal, 3=highcontrast, 4=dark, 5=colorblind) */
  byte score_info_density; /**< Information density (0=full, 1=compact, 2=minimal) */
  byte
      score_layout_template; /**< Layout template (0=default, 1=combat, 2=roleplay, 3=explorer, 4=caster) */
  byte score_section_order[8]; /**< Custom section ordering for score display */

  /* Device destruction tracking to prevent abuse */
  time_t last_device_destruction;  /**< Timestamp of last device destruction */
  int devices_destroyed_today;     /**< Number of devices destroyed in past 24 hours */
  time_t device_creation_cooldown; /**< Timestamp until when device creation is blocked */
  time_t last_device_recharge;     /**< Timestamp of last out-of-combat device recharge */

  /* PvP timer - tracks when PvP flag was enabled */
  time_t pvp_timer; /**< Timestamp when PvP was enabled, prevents turning off for 15 minutes */

  /* Highest vessel insurance claim applied to this player file. */
  unsigned long long vessel_insurance_claim_id;

  /* Highest NPC-merchant consequence applied to this player file. */
  unsigned long long vessel_merchant_consequence_id;

  /* The newest vessel settlement whose gold this player file holds. */
  unsigned long long vessel_settlement_id;

  struct player_invention inventions[MAX_PLAYER_INVENTIONS];
  int num_inventions;

  /* Perks System - Stage-based progression */
  struct stage_data stage_info;          /**< Current stage and stage XP within level */
  int perk_points[NUM_CLASSES];          /**< Unspent perk points per class */
  struct char_perk_data *perks;          /**< Linked list of acquired perks */
  ubyte perk_toggles[PERK_TOGGLE_BYTES]; /**< Bitfield tracking toggled perks, 1 bit per id */

  /* Perfect Kill tracking (Rogue Assassin perk) */
  time_t perfect_kill_last_combat; /**< Timestamp of last combat end */
  bool perfect_kill_used;          /**< Whether perfect kill was used this combat cycle */

  /* Alchemist Chimeric Transmutation tracking (Mutagenist Tier 4) */
  time_t chimeric_breath_last_combat; /**< Timestamp of last combat end for chimeric breath */
  bool chimeric_breath_used;          /**< Whether chimeric breath was used this combat cycle */

  /* Wizard Evoker perks */
  time_t
      maximize_spell_cooldown;   /**< Timestamp until when free maximize spell is available again */
  time_t empower_spell_cooldown; /**< Timestamp until when next empower spell charge regenerates */
  int empower_spell_uses;        /**< Number of empower spell uses available (max 2) */
  int master_of_elements_type; /**< Preferred elemental damage type (DAM_FIRE, DAM_COLD, DAM_ELECTRIC), 0 = none */

  /* Wizard Controller perks */
  time_t
      persistent_spell_cooldown; /**< Timestamp until when next persistent spell charge regenerates */
  int persistent_spell_uses;     /**< Number of persistent spell uses available (max 2) */
  bool persistent_spell_active; /**< Whether persistent spell effect is active for next spell */
  time_t
      split_enchantment_cooldown; /**< Timestamp until when split enchantment is available again */

  /* Wizard Versatile Caster perks */
  int defensive_casting_timer;     /**< Legacy/display rounds for defensive casting AC bonus. */
  int defensive_casting_pulses;    /**< Paused residual interval; zero for legacy records. */
  time_t arcane_recovery_cooldown; /**< Timestamp until when arcane recovery is available again */
  int spell_shield_timer;          /**< Rounds remaining for spell shield effect (10 DR + 4 AC) */
  time_t
      spell_shield_cooldown; /**< Timestamp until when spell shield can be activated again (2 min cooldown) */
  time_t
      metamagic_reduction_cooldown; /**< Timestamp until when next metamagic reduction charge regenerates */

  /* Monk Power Strike mode - separate from power attack */
  sbyte
      power_strike; /**< Power strike value 0-2: -1 hit/+2 dam per rank for unarmed/monk weapons */
  int void_strike_timer; /**< Rounds remaining for void strike effect (+8d6 force, ignores DR) */
  time_t
      void_strike_cooldown; /**< Timestamp until when void strike can be used again (1 min cooldown) */
  int firesnake_timer; /**< Rounds remaining for fangs of fire snake effect (+1d6 fire per attack) */
  int clench_of_north_wind_timer; /**< Rounds remaining for clench of north wind effect (ice prison on next attack) */
  time_t
      clench_of_north_wind_cooldown; /**< Timestamp until when clench of the north wind can be used again (1 min cooldown) */
  int metamagic_reduction_uses;   /**< Number of metamagic reduction uses available (max 2) */
  int elemental_embodiment_timer; /**< Rounds remaining for elemental embodiment transformation */
  int elemental_embodiment_type; /**< Type of element embodied: 1=fire, 2=water, 3=air, 4=earth, 0=none */

  /* Druid Elemental Mastery */
  bool
      elemental_mastery_active; /**< Whether elemental mastery is active for next elemental spell */
  time_t
      elemental_mastery_cooldown; /**< Timestamp until when elemental mastery can be used again (5 min cooldown) */

  /* Moon-based Bonus Spell Slots System */
  int moon_bonus_spells;      /**< Maximum moon bonus spells available (based on moon phase) */
  int moon_bonus_spells_used; /**< Number of moon bonus spells used (current in use) */
  int moon_bonus_regen_timer; /**< Timer for next moon bonus spell regeneration (in ticks, regen at 1 per 5 mins) */
};

struct weird_science_level
{
  int level;
  int devices[4]; /* Max devices at spell levels 1-4 */
};

/** Specials needed only by PCs, not NPCs.  Space for this structure is
 * not allocated in memory for NPCs, but it is for PCs and the portion
 * of it labelled 'saved' is saved in the players file. */
struct player_special_data
{
  struct player_special_data_saved saved; /**< Information to be saved. */

  char *poofin;                 /**< Description displayed to room on arrival of a god. */
  char *poofout;                /**< Description displayed to room at a god's exit. */
  struct alias_data *aliases;   /**< Command aliases			*/
  long last_tell;               /**< idnum of PC who last told this PC, used to reply */
  void *last_olc_targ;          /**< ? Currently Unused ? */
  int last_olc_mode;            /**< ? Currently Unused ? */
  char *host;                   /**< Resolved hostname, or ip, for player. */
  int diplomacy_wait;           /**< Diplomacy Timer */
  int buildwalk_sector;         /**< Default sector type for buildwalk */
  bool craft_migration_unsaved; /**< A crafting migration ran at load and awaits its save. */
  char *craft_settlement_note;  /**< Message about a settled legacy order, shown at entry. */

  /* salvation spell */
  room_vnum salvation_room;
  char *salvation_name;

  /* levelup data structure - Saved data for study process. */
  struct level_data *levelup;

  int dc_bonus;                 /* used to apply dc bonuses, usually to spells.
                    Must be reset to zero manually after applying the bonus */
  byte arcane_apotheosis_slots; /* used with the apotheosis command to store spell slots
                                   to be used in place of wand or staff charges.  These stored
                                  slots decay at a rate of 1 per 6-second round and cannot have
                                  more than 9 stored at any given time.  They are not saved over
                                  reboots/copyovers/character quitting. */
  char *new_mail_receiver;
  char *new_mail_subject;
  char *new_mail_content;
  byte has_eldritch_knight_spell_critical;
  struct transport_job *transport_job; /* Runtime-owned arrival, never serialized. */
  int destination;                     /* Stable destination vnum for carriage and sailing. */
  int travel_timer;                    // used for carriage and sailing systems
  int travel_type;                     // used for carriage and sailing systems
  int travel_locale;                   // used for carriage and sailing systems
  int bane_race;                       // used in applyoil command to create a proper bane weapon
  int bane_subrace;                    // used in applyoil command to create a proper bane weapon
  int augment_psp;                     // used when augmenting psionic powers
  int temp_attack_roll_bonus; // used when needing to add to an attack roll from outside, and before calling the attack_roll function
  int dam_co_holder_ndice;    // a holder for number of damage dice for psionic_concussive_onslaught
  int dam_co_holder_sdice;    // a holder for size of damage dice for psionic_concussive_onslaught
  int dam_co_holder_bonus;    // a holder for bonus to damage for psionic_concussive_onslaught
  int save_co_holder_dc_bonus; // a holder for bonus to save dc for psionic_concussive_onslaught
  bool cosmic_awareness;       // cosmic awareness psionic power and command
  int energy_conversion[NUM_DAM_TYPES]; // energy conversion ability

  int casting_class;   // The class number that is currently casting a spell
  sbyte canCastInnate; // for innate racial skills and other innate powers

  int concussive_onslaught_duration;
  bool has_banishment_been_attempted; // for use with holy/unholy champion banishment attempt
  struct obj_data *outfit_obj;
  int outfit_type;
  char *outfit_desc;
  char *outfit_confirmation;

  short mark_rounds;             // number of rounds a character has marked their opponent for
  struct char_data *mark_target; // person the character is marking for assassination
  int death_attack_hit_bonus;
  int death_attack_dam_bonus;
  room_vnum walkto_location;

  struct char_data *judgement_target;   // target of an inquisitor's judgement
  struct char_data *inq_studied_target; // target of the Studied Target perk
  int inq_greater_judgment_type;        // selected judgment type for Greater Judgment perk (0-9)
  int inq_last_spell_cast;              // last inquisitor spell cast (for Righteous Strike perk)
  int inq_righteous_strike_rounds;      // rounds remaining for Righteous Strike bonus
  bool inq_master_tracker_alerted;      // whether Master Tracker has already alerted this room/zone

  // for the self buffing system
  int buff_slot;
  struct buff_sequence *buff_sequence; /* Runtime-only native continuation. */
  bool is_buffing;
  struct char_data *buff_target;
  char *unstuck;
  int weapon_touch_spell;
  int touch_spell_queued;

  int buildwalk_flags[RF_ARRAY_MAX];
  char *buildwalk_name;
  char *buildwalk_desc;

  char *downgrade_confirm;

  char *forge_as_signature;
  int forge_check;
  char *retainer_mail_recipient;

  bool surveyed_room;

  char *clan_leave_code;

  /* Device destroy confirmation */
  char *device_destroy_confirm;
  int device_destroy_inv_idx;
};

/** Special data used by NPCs, not PCs */
struct mob_special_data
{
  memory_rec *memory;         /**< List of PCs to remember */
  byte attack_type;           /**< The primary attack type (bite, sting, hit, etc.) */
  byte default_pos;           /**< Default position (standing, sleeping, etc.) */
  byte damnodice;             /**< The number of dice to roll for damage */
  byte damsizedice;           /**< The size of each die rolled for damage. */
  double frustration_level;   /**< The anger/frustration level of the mob */
  byte subrace[MAX_SUBRACES]; // SubRace
  sbyte tier;                 /**< Encounter-strength tier, or -1 for legacy */
  struct quest_entry *quest;  // quest info for a mob (homeland-port)
  room_rnum loadroom;         // mob loadroom saved
  /* echo system */
  byte echo_is_zone;    // display the echo to entire zone
  byte echo_frequency;  // how often to display echo
  byte echo_sequential; // sequential/random
  sh_int echo_count;    // how many echos
  char **echo_entries;  // echo array
  sh_int current_echo;  // keep track of the current echo, for sequential echos
  /* path system */
  int path_index;
  int path_delay;
  int path_reset;
  int path_size;
  int path[MAX_PATH];
  /* a (generally) boolean macro that marks whether a proc fired, general use is
       for zone-procs */
  int proc_fired;
  room_rnum temp_room_data; /* for homeland, for storing temporary room data */
  bool hostile;             // used for encounters, hostile mobs will aggro after a timer
  bool sentient;   // used for encounters, sentient mobs can be bribeed, intimidated, bluffed, etc.
  int aggro_timer; // used for encounters, this timer will start for hostile mobs, after which the aggro flag will be applied
  int extract_timer; // used for encounters.  This timer is set when the player(s) leave the room.  When timer ends, mob will be extracted
  int peaceful_timer; // used for encounter. While active hostile encounters are suspended, and the player(s) can leave the room
  bool coersion_attempted
      [5]; // used for encounters to track if they've been coerced before (intimidate, bluff, stealth and diplomacy)
  int hunt_type; // for hunts, used to track which hunt entry it is on the huhnt table
  int hunt_cooldown; // for hunts, when hunt expires, this is set to 5 minutes, at which point it will be extracted
  uint64_t hunt_generation; /* Active-hunt generation this target belongs to. */
  int temp_feat;
  byte spells_known[MAX_SPELLS]; /* Changed from int to byte - saves 6KB per mob! */

  /* Spell slot system for mobs */
  int spell_slots[10];     /* Current spell slots per circle (0-9) */
  int max_spell_slots[10]; /* Maximum spell slots per circle (0-9) */
  time_t last_slot_regen;  /* Timestamp of last spell slot regeneration */

  /* Known spell slot system for mobs (max 2 slots per known spell, regenerate 1 per minute) */
  byte known_spell_slots[MAX_SPELLS]; /* Current slots per known spell (max 2) */
  time_t last_known_slot_regen;       /* Timestamp of last known spell slot regeneration */

  time_t rol_gate_cooldown_until;        /* RoL demon/devil gate-attempt cooldown */
  time_t rol_gate_expire_at;             /* RoL gated-creature extraction deadline */
  time_t rol_planar_screech_ready_at;    /* RoL Vrock screech cooldown */
  time_t rol_planar_spore_ready_at;      /* RoL Vrock spore cooldown */
  time_t rol_planar_spike_ready_at;      /* RoL Spinagon spike cooldown */
  time_t rol_planar_captive_kill_at;     /* RoL Succubus delayed kiss deadline */
  time_t rol_planar_dance_step_at;       /* RoL Vrock dance stage deadline */
  time_t rol_planar_dance_reset_at;      /* RoL Vrock dance reuse deadline */
  time_t rol_darkhold_darkness_ready_at; /* RoL shadow-fiend darkness cooldown */
  time_t rol_darkhold_steal_ready_at;    /* RoL shadow-fiend mind-steal cooldown */
  byte rol_planar_dance_stage;           /* RoL Vrock dance stage, zero when idle */
  bool rol_planar_dance_leader;          /* RoL Vrock dance cohort timer owner */
  bool rol_planar_captive_active;        /* RoL Glabrezu/Marilith captive state */
  bool rol_gated_creature;               /* RoL gate result; cannot recursively gate */
  long rol_bandit_victim_id;             /* RoL trade-bandit toll target */
  int rol_bandit_fee_gold;               /* RoL trade-bandit toll in target gold */
  time_t rol_bandit_expire_at;           /* RoL trade-bandit one-shot cleanup deadline */
  bool rol_alert_fired;                  /* Converted alert caller has shouted this fight */
  long rol_dancing_dagger_owner_id;      /* RoL dancing-dagger player owner */
  int rol_dancing_dagger_object_vnum;    /* RoL dancing-dagger hidden object */
  unsigned short rol_deaths_head_cycle;  /* RoL Death's Head growth/germination cycle */
  unsigned short rol_deaths_head_drop;   /* RoL Death's Head fruit-drop cycle */
  byte rol_deaths_head_count;            /* RoL Death's Head attack/fruit count */
  bool rol_deaths_head_initialized;      /* RoL Death's Head instance state initialized */
};

/** An affect structure. */
struct affected_type
{
  int spell;                    /**< The spell that caused this */
  int duration;                 /**< For how long its effects will last      */
  int modifier;                 /**< Added/subtracted to/from apropriate ability     */
  int location;                 /**< Tells which ability to change(APPLY_XXX). */
  int bitvector[AF_ARRAY_MAX];  /**< Tells which bits to set (AFF_XXX). */
  int bitvector2[AF_ARRAY_MAX]; /**< Tells which bits to set (AFF2_XXX). */

  int bonus_type; /**< What type of bonus (if this is a bonus) is this. */
  long source_id; /**< Runtime source owner; zero for ordinary affects. */

  struct affected_type *next; /**< The next affect in the list of affects. */
  int specific;
};

/* The Maximum number of types that can be required to bypass DR. */
#define MAX_DR_BYPASS 3

#define DR_BYPASS_CAT_UNUSED 0    /* Unused bypass - skip. */
#define DR_BYPASS_CAT_NONE 1      /* Nothing bypasses the DR */
#define DR_BYPASS_CAT_MATERIAL 2  /* Materials that bypass the DR*/
#define DR_BYPASS_CAT_MAGIC 3     /* Magical weapons bypass the DR */
#define DR_BYPASS_CAT_DAMTYPE 4   /* DR Damage types that bypass the DR */
#define DR_BYPASS_CAT_ALIGNMENT 5 // Alignment types that bypass the DR

#define DR_DAMTYPE_BLUDGEONING 0 /* Bludgeoning damage bypasses the DR */
#define DR_DAMTYPE_SLASHING 1    /* Slashing damage bypasses the DR */
#define DR_DAMTYPE_PIERCING 2    /* Piercing damage bypasses the DR */
#define NUM_DR_DAMTYPES 3

#define DR_ALIGNTYPE_EVIL 1
#define DR_ALIGNTYPE_GOOD 2
#define DR_ALIGNTYPE_LAW 3
#define DR_ALIGNTYPE_CHAOS 4

/* Note that spells ALWAYS bypass DR! Resistances are for Spells, DR is for
 * physical damage! */

/** A damage reduction structure. */
struct damage_reduction_type
{
  int duration;   /* The duration of this DR effect. */
  int amount;     /* The amount of DR. */
  int max_damage; /* The amount of damage this DR can take before it dissipates.  -1 is perm. */
  int spell;      /* Spell granting this DR. */
  int feat;       /* Feat granting this DR. */

  /* The following values can be a bit confusing - So a clarification
     * is in order.
     *
     * 'bypass_cat' is an array of integer values (one of the above defines)
     * 'bypass_val' is an array of integer values that expands upon the category.
     *
     * 'bypass_val' only has values for the following categories:
     *
     * DR_BYPASS_CAT_MATERIAL - The value is the corresponding material.
     * DR_BYPASS_CAT_DAMTYPE- The value is the corresponding damage type.
     *
     * MAX_DR_BYPASS sets the maximum number of bypasses that can be set
     * on a particular DR.  For simplicity, bypasses are only 'OR' separated...
     * meaning that if a dr 10 has two categories, for example magic and spell, it
     * would be DR 10/(magic or spell)
     */
  int bypass_cat[MAX_DR_BYPASS]; /* Category of bypass */
  int bypass_val[MAX_DR_BYPASS]; /* Value (required for certain categories) */

  struct damage_reduction_type *next;
};

/* Structure for levelup data - Used as a temporary storage area during 'study' command
 * Ascess via the LEVELUP(ch) macro. */

struct level_data
{
  int level;
  int class;
  int feats[NUM_FEATS];
  int combat_feats[NUM_CFEATS][FT_ARRAY_MAX];
  int school_feats[NUM_SFEATS];
  int boosts[6];
  bool skill_focus[MAX_ABILITIES + 1][NUM_SKFEATS]; /* Data for FEAT_SKILL_FOCUS */

  /* Feat point information */
  int feat_points;
  int class_feat_points;
  int epic_feat_points;
  int epic_class_feat_points;
  int teamwork_feat_points;

  /* Ability, skill, boost information */
  int practices;
  int trains;
  int num_boosts;

  int spell_circle;
  int favored_slot;

  int feat_type;
  int tempFeat;
  int feat_weapons[NUM_FEATS];
  int feat_skills[NUM_FEATS];
  /*        int spells_known[NUM_SPELLS];*/
  int spell_slots[10];
  int spells_learned[MAX_SPELLS];

  /* setting stats */
  int str;
  int dex;
  int con;
  int inte;
  int wis;
  int cha;

  // Sorcerer Bloodline Subtype
  int sorcerer_bloodline_subtype;
  // Alchemist Discoveries
  int discoveries[NUM_ALC_DISCOVERIES];
  int tempDiscovery;
  int grand_discovery;
  int skills[MAX_SKILLS + 1];
  int paladin_mercies[NUM_PALADIN_MERCIES];
  int tempMercy;
  int blackguard_cruelties[NUM_BLACKGUARD_CRUELTIES];
  int tempCruelty;
  int dragonborn_draconic_ancestry;
  int high_elf_cantrip; // the cantrip selected that high elves can cast at will.  Set in study menu
  int languages[NUM_LANGUAGES];

  int eidolon_base_form;
  int eidolon_evolutions[NUM_EVOLUTIONS];
  int summoner_aspects[NUM_EVOLUTIONS];
  int temp_evolution;
  int necromancer_bonus_levels; // 1 for arcane, 2 for divine
  int dragon_rider_dragon_type;
  int dragon_rider_bond_type;
};

/** The list element that makes up a list of characters following this
 * character. */
struct follow_type
{
  struct char_data *follower; /**< Character directly following. */
  struct follow_type *next;   /**< Next character following. */
};

struct bag_data
{
  struct obj_data *bag1;
  struct obj_data *bag2;
  struct obj_data *bag3;
  struct obj_data *bag4;
  struct obj_data *bag5;
  struct obj_data *bag6;
  struct obj_data *bag7;
  struct obj_data *bag8;
  struct obj_data *bag9;
  struct obj_data *bag10;
};


/*
 *  PDH 11/17/97
 *  structs for moving room (zone) connections
 *
 *  structure of the *.wld file where:
 *  <dirD>      direction to enter the moving room (constant)
 *  <reset>     number of zone pulses between resets (constant)
 *  <random>    0=move in sequence   1=random selection
 *  <exitInfo>  0=no door  1=door  2=close  3=locked  4=pickproof
 *  <keyInfo>   key number (virtual obj number) (-1 for no key)
 *  <keywords>  keywords for the door
 *
 *  <room>      virtual room number of a connecting room
 *  <dir>       direction to leave the connecting room
 *  <count>     times (1-50) this room:dir sequence occurs (mostly with random)

M <dirD> <reset> <random> <exit> <key>
message to room when in transit~
message to room when docking~
message to dest room when docking~
<room> <dir> <count>
<room> <dir> <count>
...
~
*/

#define MAX_MOVING_ROOMS 150       /* # of connectiong rooms             */
#define ENDMOVING ((room_num) - 2) /* end of moving room list in from[] */

struct moving_room_data
{ /*  all room num are VNUM  */
  /*  current state  */
  int resetZonePulse; /* zone pulses per reset         */
  int currentInbound; /* current conn room (array idx) */

  /*  constants  */
  room_num destination; /* the target room               */
  int inbound_dir;      /* the in/out dir of target room */
  int randomMove;       /* whether room moves randomly   */
  sh_int exitInfo;      /* door type                     */
  obj_num keyInfo;      /* virtual key number            */
  char *keywords;       /* keywords                      */

  room_num *from; /* array of from rooms           */
  int *fromDir;   /* array of from dirs            */

  char *msg_transit;
  char *msg_docking;
  char *msg_dest_docking;

  struct room_direction_data *dir_option[NUM_OF_DIRS]; /* Directions */
};

struct oldNextMove
{
  int nextDir;
  int oldDir;
  room_num nextRoom;
  room_num oldRoom;
  room_num moveRoom;
};

/* A failed or unfinished restore must never authorize snapshot replacement. */
enum pet_roster_load_state
{
  PET_ROSTER_UNLOADED,
  PET_ROSTER_LOADED,
  PET_ROSTER_LOAD_FAILED
};

/* Saved pets are either following their owner or held at a keeper.  Stored rows
 * survive ordinary active snapshots so an owner can reclaim the same pet. */
enum pet_row_state
{
  PET_STATE_ACTIVE = 0,
  PET_STATE_STORED = 1
};

enum pet_behavior
{
  PET_BEHAVIOR_FOLLOW, /* Native following and automatic assistance. */
  PET_BEHAVIOR_WAIT,
  PET_BEHAVIOR_PASSIVE,
  PET_BEHAVIOR_ASSIST,
  PET_BEHAVIOR_GUARD,
  NUM_PET_BEHAVIORS
};

/** Master structure for PCs and NPCs. */
struct objsave_gear_imbue;

struct char_data
{
  int pfilepos;          /**< PC playerfile pos and id number */
  mob_rnum nr;           /**< NPC real instance number */
  int coords[2];         /**< Current coordinate location, used in wilderness. */
  room_rnum in_room;     /**< Current location (real room number) */
  room_rnum was_in_room; /**< Previous location for linkdead people  */
  struct domain_entity_handle domain_previous_room; /**< Stable detached origin. */
  uint64_t event_owner_generation;                  /**< Runtime character incarnation. */
  uint64_t domain_event_generation;                 /**< Typed-event character incarnation. */
  uint64_t periodic_event_generation;               /**< Periodic-owner incarnation. */
  int wait;                                         /**< Remaining 100 ms action-delay ticks. */
  uint64_t wait_last_tick;    /**< Last monotonic runtime tick applied to wait. */
  bool wait_tick_initialized; /**< Whether wait_last_tick has a valid baseline. */

  struct char_player_data player;              /**< General PC/NPC data */
  struct char_ability_data real_abils;         /**< Abilities without modifiers */
  struct char_ability_data aff_abils;          /**< Abilities with modifiers */
  struct char_ability_data disguise_abils;     /* wildshape/shapechange/etc bonuses */
  struct char_point_data points;               /**< Point/statistics */
  struct char_point_data real_points;          /**< Point/statistics */
  struct char_special_data char_specials;      /**< PC/NPC specials	  */
  struct player_special_data *player_specials; /**< PC specials		  */
  struct mob_special_data mob_specials;        /**< NPC specials		  */

  struct affected_type *affected;                    /**< affected by what spells    */
  struct char_data *affected_next;                   /**< Runtime affected-owner registry link. */
  struct char_data *affected_prev;                   /**< Runtime affected-owner registry link. */
  bool affected_registered;                          /**< Runtime affected-owner registry state. */
  bool affected_registry_live;                       /**< Eligible live-world registry owner. */
  struct event_runtime_handle affected_event_handle; /**< Sole affect-duration event. */
  struct char_data *character_periodic_next;         /**< Character periodic-owner registry link. */
  struct char_data *character_periodic_prev;         /**< Character periodic-owner registry link. */
  struct event_runtime_handle character_periodic_event_handle; /**< Nearest maintenance deadline. */
  unsigned long character_periodic_due_pulse; /**< Intended periodic-event deadline. */
  bool character_periodic_registered;         /**< Character periodic registry membership. */
  struct char_data *point_update_next;        /**< Mud-hour player registry link. */
  struct char_data *point_update_prev;        /**< Mud-hour player registry link. */
  bool point_update_registered;               /**< Mud-hour player registry membership. */
  unsigned char active_world_state;           /**< Active, cooling, or dormant state. */
  uint32_t active_world_work_reasons;         /**< Explicit autonomous work agenda. */
  unsigned long active_world_fixed_due;       /**< Next fixed-cadence agenda deadline. */
  unsigned long active_world_wander_due;      /**< Next randomized wander decision. */
  unsigned long active_world_reaction_due;    /**< Next one-shot local reaction. */
  unsigned long active_world_resource_due;    /**< Next consumed-resource recovery deadline. */
  struct event_runtime_handle active_world_event_handle; /**< Earliest autonomous-work deadline. */
  struct event_runtime_handle phenomenon_interest_event; /**< Temporary perceived-danger owner. */
  uint64_t phenomenon_interest_id;                       /**< Current phenomenon incarnation. */
  struct primary_activity *primary_activity;
  struct objsave_gear_imbue *pending_gear_imbue;
  bool gear_imbue_in_progress;       /**< One intentional timed activity. */
  struct ready_action *ready_action; /**< Ephemeral entity-topic listener. */
  struct event_runtime_handle bleeding_critical_event;
  uint64_t bleeding_critical_due;
  uint64_t bleeding_critical_turn;
  uint64_t bleeding_critical_version;
  int bleeding_critical_pulses;
  struct event_runtime_handle defensive_casting_event;
  uint64_t defensive_casting_due;
  uint64_t defensive_casting_turn;
  uint64_t combat_turn_serial; /**< Semantic turns begun in this character incarnation. */
  struct combat_encounter_data *combat_encounter; /**< Runtime fight-session owner. */
  struct combat_encounter_participant *combat_encounter_participant; /**< Membership node. */
  struct obj_data *equipment[NUM_WEARS]; /**< Equipment array            */

  struct obj_data *carrying;    /**< List head for objects in inventory */
  struct bag_data *bags;        /**< List head for objects in various bags */
  struct descriptor_data *desc; /**< Descriptor/connection info; NPCs = NULL */

  long id;                              /**< used by DG triggers - unique id */
  struct trig_proto_list *proto_script; /**< list of default triggers */
  struct script_data *script;           /**< script info for the object */
  struct script_memory *memory;         /**< for mob memory triggers */

  struct char_data *next_in_room;  /**< Next PC in the room */
  struct char_data *next;          /**< Next char_data in the room */
  struct char_data *next_fighting; /**< Next in line to fight */

  struct follow_type *followers;                    /**< List of characters following */
  struct char_data *master;                         /**< List of character being followed */
  enum pet_roster_load_state pet_roster_load_state; /**< Runtime snapshot replacement guard. */
  int pet_source_spell; /**< Acquisition spell; zero for legacy/non-spell followers. */
  enum pet_behavior pet_behavior;
  long pet_data_id; /**< Stable native pet row ID; zero until the first committed snapshot. */

  struct group_data *group; /**< Character's Group */

  long pref; /**< unique session id */

  struct list_data *events;

  struct char_data *last_attacker; // mainly to prevent type_suffering from awarding exp

  int sticky_bomb[3];
  long mission_owner;
  bool dead;

  long int confuser_idnum;
  bool preserve_organs_procced;
  bool mute_equip_messages;
  /* arm count lifecycle (limb_reconcile()), runtime-only: while defer > 0 a
   * loss is noted but not acted on; reconciling guards re-entry. */
  int limb_defer;
  bool limb_reconciling;
  bool limb_dirty;
  int limb_last_hands; /* hands_have() at the last completed check */

  /* PERFMON lifecycle attribution for NPC instances; runtime-only. */
  int perf_origin_zone_vnum;
  unsigned char perf_create_reason;

  int natures_wrath_cooldown; /* Beast Master capstone cooldown (seconds) */
};

/** descriptor-related structures */
struct txt_block
{
  char *text;             /**< ? */
  int aliased;            /**< ? */
  struct txt_block *next; /**< ? */
};

/** ? */
struct txt_q
{
  struct txt_block *head; /**< ? */
  struct txt_block *tail; /**< ? */
};

/* Opaque descriptor-local state owned by systems/web_client/onboarding.c. */
struct web_onboarding_session;

/*
 * Descriptor-local role-play candidates.
 *
 * Catalog previews and the generated short-description flow must not mutate
 * the character before the final checked save. These values are shared by
 * Telnet and structured presentation and are discarded on every completed or
 * abandoned flow.
 */
#define ROLEPLAY_MAX_EXAMPLES 3
#define ROLEPLAY_EXAMPLE_MAX_BYTES 512

struct roleplay_pending_data
{
  bool short_description_active;
  int short_descriptor_1;
  int short_adjective_1;
  int short_descriptor_2;
  int short_adjective_2;

  bool background_active;
  int background;
  bool region_active;
  int region;
  bool deity_active;
  int deity;

  int example_state;
  int example_count;
  char examples[ROLEPLAY_MAX_EXAMPLES][ROLEPLAY_EXAMPLE_MAX_BYTES];
};

/** Master structure players. Holds the real players connection to the mud.
 * An analogy is the char_data is the body of the character, the descriptor_data
 * is the soul. */
struct descriptor_data
{
  socket_t descriptor;                 /**< file descriptor for socket */
  char host[HOST_LENGTH + 1];          /**< hostname */
  byte bad_pws;                        /**< number of bad pw attemps this login */
  byte idle_tics;                      /**< tics idle at password prompt		*/
  int connected;                       /**< mode of 'connectedness'		*/
  uint64_t close_output_deadline_usec; /**< Bounded graceful-close drain deadline. */
  int desc_num;                        /**< unique num assigned to desc		*/
  uint64_t event_owner_generation;     /**< Connection-scoped event generation. */
  time_t login_time;                   /**< when the person connected		*/
  char *showstr_head;                  /**< for keeping track of an internal str	*/
  char **showstr_vector;               /**< for paging through texts		*/
  int showstr_count;                   /**< number of pages to page through	*/
  int showstr_page;                    /**< which page are we currently showing?	*/
  char **str;                          /**< for the modify-str system		*/
  char *backstr;                       /**< backup string for modify-str system	*/
  size_t max_str;                      /**< maximum size of string in modify-str	*/
  long mail_to;                        /**< name for mail system			*/
  int has_prompt;                      /**< is the user at a prompt?             */
  char inbuf[MAX_RAW_INPUT_LENGTH];    /**< buffer for raw input		*/
  char last_input[MAX_INPUT_LENGTH];   /**< the last input			*/
  char small_outbuf[SMALL_BUFSIZE];    /**< standard output buffer		*/
  char *output;                        /**< ptr to the current output buffer	*/
  char **history;                      /**< History of commands, for ! mostly.	*/
  int history_pos;                     /**< Circular array position.		*/
  int bufptr;                          /**< ptr to end of current output		*/
  int bufspace;                        /**< space left in the output buffer	*/
  struct txt_block *large_outbuf;      /**< ptr to large buffer, if we need it */
  struct txt_q input;                  /**< q of unprocessed input		*/
  struct char_data *character;         /**< linked to char			*/
  struct char_data *original;          /**< original char if switched		*/
  struct descriptor_data *snooping;    /**< Who is this char snooping	*/
  struct descriptor_data *snoop_by;    /**< And who is snooping this char	*/
  struct descriptor_data *next;        /**< link to next descriptor		*/
  struct oasis_olc_data *olc;          /**< OLC info */

  protocol_t *pProtocol;    /**< Kavir plugin */
  struct list_data *events; // event system

  struct account_data *account; /**< Account system */

  /* Board system fields */
  int board_id;         /**< Board ID for board posting system */
  char *board_title;    /**< Title being written for board post */
  int reply_to_post_id; /**< Post ID being replied to (0 = not a reply) */

  /* Short description setup tracking */
  bool forced_short_desc_setup; /**< TRUE if forced to set short desc before game entry */
  struct roleplay_pending_data
      roleplay_pending; /**< Uncommitted RP previews; never character authority */

  /* Structured web onboarding (src/systems/web_client/onboarding.c) */
  int web_onboarding_version;    /**< Client-declared protocol version, 0 = none */
  int web_onboarding_revision;   /**< Increases on every emitted onboarding state */
  int web_onboarding_last_state; /**< Last CON_ state emitted, -1 = none */
  bool web_onboarding_dirty;     /**< Force a re-emit at the same state */
  int web_onboarding_error;      /**< Bounded validation error enum, 0 = none */
  struct web_onboarding_session
      *web_onboarding_session; /**< Private v2 transfer, result, and rate state */
};

/* other miscellaneous structures */

/** Fight message display. This structure is used to hold the information to
 * be displayed for every different violent hit type. */
struct msg_type
{
  char *attacker_msg; /**< Message displayed to attecker. */
  char *victim_msg;   /**< Message displayed to victim. */
  char *room_msg;     /**< Message displayed to rest of players in room. */
};

/** An entire message structure for a type of hit or spell or skill. */
struct message_type
{
  struct msg_type die_msg;   /**< Messages for death strikes. */
  struct msg_type miss_msg;  /**< Messages for missed strikes. */
  struct msg_type hit_msg;   /**< Messages for a succesful strike. */
  struct msg_type god_msg;   /**< Messages when trying to hit a god. */
  struct message_type *next; /**< Next set of messages. */
};

/** Head of list of messages for an attack type. */
struct message_list
{
  int a_type;               /**< The id of this attack type. */
  int number_of_attacks;    /**< How many attack messages to chose from. */
  struct message_type *msg; /**< List of messages.			*/
};

/** Social message data structure. */
struct social_messg
{
  int act_nr;              /**< The social id. */
  char *command;           /**< The command to activate (smile, wave, etc.) */
  char *sort_as;           /**< Priority of social sorted by this. */
  int hide;                /**< If true, and target can't see actor, target doesn't see */
  int min_victim_position; /**< Required Position of victim */
  int min_char_position;   /**< Required Position of char */
  int min_level_char;      /**< Minimum PC level required to use this social. */

  /* No argument was supplied */
  char *char_no_arg;   /**< Displayed to char when no argument is supplied */
  char *others_no_arg; /**< Displayed to others when no arg is supplied */

  /* An argument was there, and a victim was found */
  char *char_found;   /**< Display to char when arg is supplied */
  char *others_found; /**< Display to others when arg is supplied */
  char *vict_found;   /**< Display to target arg */

  /* An argument was there, as well as a body part, and a victim was found */
  char *char_body_found;   /**< Display to actor */
  char *others_body_found; /**< Display to others */
  char *vict_body_found;   /**< Display to target argument */

  /* An argument was there, but no victim was found */
  char *not_found; /**< Display when no victim is found */

  /* The victim turned out to be the character */
  char *char_auto;   /**< Display when self is supplied */
  char *others_auto; /**< Display to others when self is supplied */

  /* If the char cant be found search the char's inven and do these: */
  char *char_obj_found;   /**< Social performed on object, display to char */
  char *others_obj_found; /**< Social performed on object, display to others */
};

/** Describes bonuses, or negatives, applied to thieves skills. In practice
 * this list is tied to the character's dexterity attribute. */
struct dex_skill_type
{
  sh_int p_pocket; /**< Alters the success rate of pick pockets */
  sh_int p_locks;  /**< Alters the success of pick locks */
  sh_int traps;    /**< Historically alters the success of trap finding. */
  sh_int sneak;    /**< Alters the success of sneaking without being detected */
  sh_int hide;     /**< Alters the success of hiding out of sight */
};

/** Describes the bonuses applied for a specific value of a character's
 * strength attribute. */
struct dex_app_type
{
  sh_int reaction;  /**< Historically affects reaction savings throws. */
  sh_int miss_att;  /**< Historically affects missile attacks */
  sh_int defensive; /**< Alters character's inherent armor class */
};

/** Describes the bonuses applied for a specific value of a character's
 * strength attribute. */
struct str_app_type
{
  sh_int tohit;   /**< To Hit (THAC0) Bonus/Penalty        */
  sh_int todam;   /**< Damage Bonus/Penalty                */
  int carry_w;    /**< Maximum weight that can be carrried */
  sh_int wield_w; /**< Maximum weight that can be wielded  */
};

/** Describes the bonuses applied for a specific value of a character's
 * wisdom attribute. */
struct wis_app_type
{
  byte bonus; /**< how many practices player gains per lev */
};

/** Describes the bonuses applied for a specific value of a character's
 * intelligence attribute. */
struct int_app_type
{
  byte learn; /**< how many % a player learns a spell/skill */
};

/** Describes the bonuses applied for a specific value of a
 * character's constitution attribute. */
struct con_app_type
{
  sh_int hitp; /**< Added to a character's new MAXHP at each new level. */
};

/** Describes the bonuses applied for a specific value of a
 * character's charisma attribute. */
struct cha_app_type
{
  sh_int cha_bonus; /* charisma bonus */
};
/** Stores the current phase and associated bonuses of the three moons. */
struct moon_data
{
  int solinari_phase; /* Good Moon                  */
  int lunitari_phase; /* Neutral Moon               */
  int nuitari_phase;  /* Evil Moon                  */
  int solinari_st;    /* Good Saving Throw Mod      */
  int lunitari_st;    /* Neutral Saving Throw Mod   */
  int nuitari_st;     /* Evil Saving Throw Mod      */
  int solinari_sp;    /* Good Spell Bonus           */
  int lunitari_sp;    /* Neutral Spell Bonus        */
  int nuitari_sp;     /* Evil Spell Bonus           */
  int solinari_lv;    /* Good Spell Level           */
  int lunitari_lv;    /* Neutral Spell Level        */
  int nuitari_lv;     /* Evil Spell Level           */
};

/** Stores, and used to deliver, the current weather information
 * in the mud world. */
struct weather_data
{
  int pressure; /**< How is the pressure ( Mb )? */
  int change;   /**< How fast and what way does it change? */
  int sky;      /**< How is the sky? */
  int sunlight; /**< And how much sun? */
  struct moon_data moons;
};

/** Element in monster and object index-tables.
 NOTE: Assumes sizeof(mob_vnum) >= sizeof(obj_vnum) */
struct index_data
{
  mob_vnum vnum; /**< virtual number of this mob/obj   */
  int number;    /**< number of existing units of this mob/obj  */
  /** Point to any SPECIAL function assoicated with mob/obj.
     * Note: These are not trigger scripts. They are functions hard coded in
     * the source code. */
  SPECIAL_DECL(*func);

  struct spec_binding *spec_binding; /**< Owned authored special-procedure binding. */
  struct spec_effective_binding *effective_binding; /**< Owned effective binding history. */
  char *farg;                                       /**< String argument for special function. */
  struct trig_data *proto;                          /**< Points to the trigger prototype. */
};

/** Master linked list for the mob/object prototype trigger lists. */
struct trig_proto_list
{
  int vnum;                     /**< vnum of the trigger   */
  struct trig_proto_list *next; /**< next trigger          */
};

struct guild_info_type
{
  int pc_class;
  room_vnum guild_room;
  int direction;
};

/* Staff Ran Event Data */
struct staffevent_struct
{
  int event_num;  /* index # reference for event happening */
  int ticks_left; /* time left for event */
  int delay;      /* time between the events */
};

/** Happy Hour Data */
struct happyhour
{
  int qp_rate;       // % increase in qp
  int exp_rate;      // % increase in exp
  int gold_rate;     // % increase in gold
  int treasure_rate; // % increase in treasure drop
  int ticks_left;    // time left for happyhour
};

/** structure for list of recent players (see 'recent' command) */
struct recent_player
{
  int vnum;                       /* The ID number for this instance */
  char name[MAX_NAME_LENGTH + 1]; /* The char name of the player     */
  bool new_player;                /* Is this a new player?           */
  bool copyover_player;           /* Is this a player that was on during the last copyover? */
  time_t time;                    /* login time                      */
  char host[HOST_LENGTH + 1];     /* Host IP address                 */
  struct recent_player *next;     /* Pointer to the next instance    */
};

/* Config structs */

/** The game configuration structure used for configurating the game play
 * variables. */
struct game_data
{
  int pk_allowed;              /**< Is player killing allowed?    */
  int pt_allowed;              /**< Is player thieving allowed?   */
  int level_can_shout;         /**< Level player must be to shout.   */
  int holler_move_cost;        /**< Cost to holler in move points.    */
  int tunnel_size;             /**< Number of people allowed in a tunnel.*/
  int max_exp_gain;            /**< Maximum experience gainable per kill.*/
  int max_exp_loss;            /**< Maximum experience losable per death.*/
  int experience_multiplier;   /**< Percentage multiplier for experience gain (100 = normal).*/
  int max_npc_corpse_time;     /**< Num tics before NPC corpses decompose*/
  int max_pc_corpse_time;      /**< Num tics before PC corpse decomposes.*/
  int idle_void;               /**< Num tics before PC sent to void(idle)*/
  int idle_rent_time;          /**< Num tics before PC is autorented.   */
  int idle_max_level;          /**< Level of players immune to idle.     */
  int dts_are_dumps;           /**< Should items in dt's be junked?   */
  int load_into_inventory;     /**< Objects load in immortals inventory. */
  int track_through_doors;     /**< Track through doors while closed?    */
  int no_mort_to_immort;       /**< Prevent mortals leveling to imms?    */
  int disp_closed_doors;       /**< Display closed doors in autoexit?    */
  int diagonal_dirs;           /**< Are there 6 or 10 directions? */
  int map_option;              /**< MAP_ON, MAP_OFF or MAP_IMM_ONLY      */
  int map_size;                /**< Default size for map command         */
  int minimap_size;            /**< Default size for mini-map (automap)  */
  int script_players;          /**< Is attaching scripts to players allowed? */
  double min_pop_to_claim;     /**< Minimum popularity percentage required to claim a zone */
  int use_introduction_system; /**< Use the introduction system for character names? */
  int perk_system;             /**< Is the perk system enabled? */

  char *OK;       /**< When player receives 'Okay.' text. */
  char *HUH;      /**< Response to an unrecognized command. */
  char *NOPERSON; /**< 'No one by that name here.' */
  char *NOEFFECT; /**< 'Nothing seems to happen.' */
};

// automatic hour happy info saved in game config, cedit
struct happy_hour_data
{
  int qp;       // percent increase in number of qp
  int exp;      // percent increase in exp
  int gold;     // percent increase in gold
  int treasure; // percent increase in random treasure chance
  int chance;   // percent chance the happy hour will occur each rl hour
};

/** The rent and crashsave options. */
struct crash_save_data
{
  int free_rent;          /**< Should the MUD allow rent for free?   */
  int max_obj_save;       /**< Max items players can rent.           */
  int min_rent_cost;      /**< surcharge on top of item costs.       */
  int auto_save;          /**< Does the game automatically save ppl? */
  int autosave_time;      /**< if auto_save=TRUE, how often?         */
  int crash_file_timeout; /**< Life of crashfiles and idlesaves.     */
  int rent_file_timeout;  /**< Lifetime of normal rent files in days */
};

/** Important room numbers. This structure stores vnums, not real array
 * numbers. */
struct room_numbers
{
  room_vnum mortal_start_room;  /**< vnum of room that mortals enter at.  */
  room_vnum mortal_start_room2; /**< vnum of room that mortals enter at.  */
  room_vnum immort_start_room;  /**< vnum of room that immorts enter at.  */
  room_vnum frozen_start_room;  /**< vnum of room that frozen ppl enter.  */
  room_vnum donation_room_1;    /**< vnum of donation room #1.            */
  room_vnum donation_room_2;    /**< vnum of donation room #2.            */
  room_vnum donation_room_3;    /**< vnum of donation room #3.            */
};

/** Operational game variables. */
struct game_operation
{
  ush_int DFLT_PORT;        /**< The default port to run the game.  */
  char *DFLT_IP;            /**< Bind to all interfaces.     */
  char *DFLT_DIR;           /**< The default directory (lib).    */
  char *LOGNAME;            /**< The file to log messages to.    */
  int max_playing;          /**< Maximum number of players allowed. */
  int max_filesize;         /**< Maximum size of misc files.   */
  int max_bad_pws;          /**< Maximum number of pword attempts.  */
  int siteok_everyone;      /**< Everyone from all sites are SITEOK.*/
  int nameserver_is_slow;   /**< Is the nameserver slow or fast?   */
  int use_new_socials;      /**< Use new or old socials file ?      */
  int auto_save_olc;        /**< Does OLC save to disk right away ? */
  char *MENU;               /**< The MAIN MENU.        */
  char *WELC_MESSG;         /**< The welcome message.      */
  char *START_MESSG;        /**< The start msg for new characters.  */
  int medit_advanced;       /**< Does the medit OLC show the advanced stats menu ? */
  int ibt_autosave;         /**< Does "bug resolve" autosave ? */
  int protocol_negotiation; /**< Enable the protocol negotiation system ? */
  int special_in_comm;      /**< Enable use of a special character in communication channels ? */
  int debug_mode;           /**< Current Debug Mode */
};

/** The Autowizard options. */
struct autowiz_data
{
  int use_autowiz;     /**< Use the autowiz feature?   */
  int min_wizlist_lev; /**< Minimun level to show on wizlist.  */
};

struct mob_stat_category
{
  int hit_points;
  int armor_class;
  int attack_bonus;
  int damage_bonus;
  int saving_throws;
  int ability_scores;
  int gold;
};

struct mob_stats_config_data
{
  struct mob_stat_category warriors;
  struct mob_stat_category arcane_casters;
  struct mob_stat_category divine_casters;
  struct mob_stat_category rogues;
};

struct player_config_data
{
  // spell damage.  This is the percent of extra damage done.
  // if 0, damage is normal.  If 20, damage will be 120% normal.
  // if -20, damage will be 80% normal.
  int psionic_power_damage_bonus;
  int divine_spell_damage_bonus;
  int arcane_spell_damage_bonus;

  int extra_hp_per_level;
  int extra_mv_per_level;

  // No player armor class can go above this value
  int armor_class_cap;

  // Levels below the player or group at which kill XP drops to 25%.
  int group_level_difference_restriction;

  // these values apply to mobs created with any kind
  // of summoning spell, such as summon creature, dragon knight,
  // mummy dust, etc.
  // The value is a percentage of the normal values. If 100
  // then the stats are unchanged.  If 80, the stats are 80%
  // of normal.  if 120, the stats are 120% normal.
  int level_1_10_summon_hp;
  int level_1_10_summon_hit_and_dam;
  int level_1_10_summon_ac;
  int level_11_20_summon_hp;
  int level_11_20_summon_hit_and_dam;
  int level_11_20_summon_ac;
  int level_21_30_summon_hp;
  int level_21_30_summon_hit_and_dam;
  int level_21_30_summon_ac;

  // spell/power prep time modifiers
  int psionic_mem_times;
  int divine_mem_times;
  int arcane_mem_times;
  int alchemy_mem_times;

  // death penalty exp loss modifier
  int death_exp_loss_penalty;
};

struct extra_game_data
{
  ubyte bag_system;
  ubyte new_player_gear;
  ubyte landmarks_system;
  ubyte allow_cexchange;
  ubyte wilderness_system;
  ubyte vessel_system;    /**< Enable unified vessel system (0=off, 1=on) */
  ubyte vessel_owner_cap; /**< Owned hulls one player may hold (1-10) */
  ubyte melee_exp_option;
  ubyte spell_cast_exp_option;
  ubyte spellcasting_time_mode; /**< 0: Standard action, 1: Per-spell seconds */
  ubyte arcane_moon_phases;     /**< Enable arcane moon phase bonus spells */
  ubyte auto_dl_mudlet_package; /**< Auto-download MUDlet package (0=no, 1=yes) */
};

/**
 Main Game Configuration Structure.
 Global variables that can be changed within the game are held within this
 structure. During gameplay, elements within this structure can be altered,
 thus affecting the gameplay immediately, and avoiding the need to recompile
 the code.
 If changes are made to values of the elements of this structure during game
 play, the information will be saved to disk.
 */
struct config_data
{
  /** Path to on-disk file where the config_data structure gets written. */
  char *CONFFILE;
  /** In-game specific global settings, such as allowing player killing. */
  struct game_data play;
  /** How is renting, crash files, and object saving handled? */
  struct crash_save_data csd;
  /** Special designated rooms, like start rooms, and donation rooms. */
  struct room_numbers room_nums;
  /** Basic operational settings, like max file sizes and max players. */
  struct game_operation operation;
  /** Autowiz specific settings, like turning it on and minimum level */
  struct autowiz_data autowiz;
  /** Automatic happy hour activation options */
  struct happy_hour_data happy_hour;
  /** player stat config data */
  struct player_config_data player_config;
  /** mob stats config data */
  struct mob_stats_config_data mob_stats;
  /** additonal game options */
  struct extra_game_data extra;
};

#ifdef MEMORY_DEBUG
#include "zmalloc.h"
#endif

/* Action types */
typedef enum
{
  atSTANDARD,
  atMOVE,
  atSWIFT
} action_type;

#define NUM_ACTIONS 3

#define ACTION_NONE 0
#define ACTION_STANDARD (1 << 0)
#define ACTION_MOVE (1 << 1)
#define ACTION_SWIFT (1 << 2)

#define MAX_CHARS_PER_ACCOUNT 100

#define MAX_UNLOCKED_CLASSES 50
#define MAX_UNLOCKED_RACES 50

/* Account data structure.  Account data is kept in the database,
 * but loaded into this structure while the player is in-game. */
struct account_data
{
  int id;
  char *name;
  char password[MAX_PWD_HASH_LENGTH + 1];
  sbyte bad_password_count;
  char *character_names[MAX_CHARS_PER_ACCOUNT];
  int experience;
  //        ush_int gift_experience;
  //        sbyte level;
  //        int account_flags;
  //        time_t last_login;
  //        sbyte read_rules;
  //        char * websiteAccount;
  //        byte polls[100];
  //        char * web_password;
  int classes[MAX_UNLOCKED_CLASSES];
  int races[MAX_UNLOCKED_RACES];
  char *email;
  bool quit_survey_completed;
  /* Runtime-only component generations/hashes for dirty persistence. */
  unsigned long long persistence_hash[4];
  unsigned long long persistence_dirty_generation[4];
  unsigned long long persistence_saved_generation[4];
  bool persistence_hash_initialized;
  //        int surveys[4];
  //        struct obj_data *item_bank;
  //        int item_bank_size;
  //        char *ignored[MAX_CHARS_PER_ACCOUNT];
};

/* structs - race data for extension of races */
struct race_data
{
  /* displaying the race */
  const char *name;   /* lower case no-spaces (for like accessing help file) */
  char *type;         /* full capitalized and spaced version */
  char *type_color;   /* full colored, capitalized and spaced version */
  char *abbrev;       /* 4 letter abbreviation */
  char *abbrev_color; /* 4 letter abbreviation colored */

  /* extended race details */
  char *descrip;       /* race description */
  char *morph_to_char; /* wildshape message to ch */
  char *morph_to_room; /* wildshape message to room */

  /* race assigned values! */
  ubyte family;           /* race's family type (iron golem would be a CONSTRUCT) */
  byte size;              /* default size class for this race */
  bool is_pc;             /* can a PC select this race to play? */
  ubyte level_adjustment; /* for pc-races: penalty to xp for race due to power */
  int unlock_cost;        /* if locked, cost to unlock in account xp */
  byte epic_adv;          /* normal, advance or epic race (pc)? */

  /* array assigned values! */
  sbyte genders[NUM_SEX];              /* this race can be this sex? */
  byte ability_mods[NUM_ABILITY_MODS]; /* modifications to base stats based on race */
  sbyte alignments[NUM_ALIGNMENTS];    /* acceptable alignments for this race */
  byte attack_types[NUM_ATTACK_TYPES]; /* race have this attack type? (when not wielding) */

  /* NULL means this anatomy supports the slot; otherwise this is the rejection message. */
  const char *wear_slot_restrictions[NUM_WEARS];
  sbyte arm_adjust; /* PC arm count is 2 plus this, see arm_count() */

  /* linked lists */
  struct race_feat_assign *featassign_list; /* list of feat assigns */
  struct affect_assign *affassign_list;     /* list of affect assigns */

  int racial_language; // automatic spoken language for race.  Mainly used in Faeurn

  /* these are only ideas for now */

  /*byte favored_class[NUM_SEX];*/ /* favored class system, not yet implemented */
  /*ush_int language;*/            /* default language - not used yet */
};

extern struct race_data race_list[];

#undef NUM_DAM_TYPES

/* Talent system accessor macros */
#ifndef TALENT_ACCESS_MACROS
#define TALENT_ACCESS_MACROS
/* Rank access; bounds-safe: talents are 1..TALENT_MAX-1. */
#define GET_TALENT_RANK(ch, talent)                                                                \
  (((ch) && (ch)->player_specials && (talent) > 0 && (talent) < MAX_TALENTS)                       \
       ? (ch)->player_specials->saved.talent_ranks[(talent)]                                       \
       : 0)

/* Backward-compatible boolean check: has at least rank 1 */
#define HAS_TALENT(ch, talent) (GET_TALENT_RANK((ch), (talent)) > 0)

/* Historical macro; now sets at least rank 1 if currently zero. Prefer using learn_talent(). */
#define SET_TALENT(ch, talent)                                                                     \
  do                                                                                               \
  {                                                                                                \
    if ((ch) && (talent) > 0 && (talent) < MAX_TALENTS && GET_TALENT_RANK((ch), (talent)) == 0)    \
      (ch)->player_specials->saved.talent_ranks[(talent)] = 1;                                     \
  } while (0)

#define GET_TALENT_POINTS(ch) ((ch)->player_specials->saved.talent_points)
#define PLR_TALENTS(ch, talent) HAS_TALENT(ch, talent)

/* Monk power strike - separate from power attack mode */
#define GET_POWER_STRIKE(ch) ((ch)->player_specials->saved.power_strike)
#endif
#endif /* _STRUCTS_H_ */
