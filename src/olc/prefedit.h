/**************************************************************************
*  File: prefedit.h                                   Part of LuminariMUD *
*  Usage: Player-level OLC for setting preferences and toggles            *
*                                                                         *
*  Created by Jamdog for tbaMUD 3.59                                      *
*  All rights reserved.  See license for complete information.            *
*                                                                         *
*  Copyright (C) 1993, 94 by the Trustees of the Johns Hopkins University *
*  CircleMUD is based on DikuMUD, Copyright (C) 1990, 1991.               *
**************************************************************************/

/* Toggle structure held for OLC purposes */
#include "core/structs.h"
#include "core/utils.h"
#include "events/domain_event_world.h"

struct prefedit_values_data
{
  int pref_flags[PR_ARRAY_MAX];
  int wimp_level;
  int page_length;
  int screen_width;
};

struct prefs_data
{
  struct domain_entity_handle target;
  bool target_is_staff;
  time_t original_pvp_timer;
  struct prefedit_values_data original;
  struct prefedit_values_data edited;
};

/* Prefedit utility macros */

/** Get the character being edited */
#define PREFEDIT_GET_CHAR domain_event_world_resolve_character(OLC_PREFS(d)->target)

/** Get a pointer to the pref toggles of the character being edited   */
#define PREFEDIT_GET_FLAGS OLC_PREFS(d)->edited.pref_flags

/** Get the wimpy level of the character being edited                 */
#define PREFEDIT_GET_WIMP_LEV OLC_PREFS(d)->edited.wimp_level

/** Get the page length of the character being edited                 */
#define PREFEDIT_GET_PAGELENGTH OLC_PREFS(d)->edited.page_length

/** Get the screen width of the character being edited                */
#define PREFEDIT_GET_SCREENWIDTH OLC_PREFS(d)->edited.screen_width

/** Get one of the flag array elements for the character being edited */
#define PREFEDIT_GET_FLAG(i) PREFEDIT_GET_FLAGS[(i)]

/** Get the state of a flag (on/off) for the character being edited   */
#define PREFEDIT_FLAGGED(flag) IS_SET_AR(PREFEDIT_GET_FLAGS, (flag))

/* Prefedit OLC sub-modes */
#define PREFEDIT_MAIN_MENU 0
#define PREFEDIT_PROMPT 1
#define PREFEDIT_COLOR 2
#define PREFEDIT_PAGELENGTH 3
#define PREFEDIT_SCREENWIDTH 4
#define PREFEDIT_WIMPY 5
#define PREFEDIT_CONFIRM_SAVE 6
#define PREFEDIT_SYSLOG 7
#define PREFEDIT_TOGGLE_MENU 8
#define PREFEDIT_ENCOUNTERS 9
#define PREFEDIT_EXTRA_TOGGLE_MENU 10

/* External Functions in prefedit.c */
void prefedit_Restore_Defaults(struct descriptor_data *d);
void prefedit_parse(struct descriptor_data *d, char *arg);
ACMD_DECL(do_oasis_prefedit);
