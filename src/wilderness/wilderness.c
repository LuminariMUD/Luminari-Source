/* LuminariMUD Procedurally generated wilderness.
   Author:  Ornir

   CRITICAL MEMORY MANAGEMENT NOTES FOR AUDITORS:

   This file implements a safe memory management pattern for dynamic wilderness
   room strings (names and descriptions). The pattern prevents both memory leaks
   and double-free crashes:

   1. STATIC DEFAULTS: Rooms start with pointers to static strings
   2. DYNAMIC OVERRIDES: Regions/paths can replace with strdup() allocations
   3. SAFE FREE CHECKS: Always verify pointer != static_string before free()
   4. NO LEAKS: Previous dynamic strings are freed before replacement
   5. NO CRASHES: Static strings are never freed
   6. RECYCLING SAFE: Room cleanup doesn't free strings (handled on reuse)

   Key functions with memory management:
   - assign_wilderness_room(): Main memory allocation/deallocation
   - event_check_occupied(): Room recycling (does NOT free strings)
   - char_to_room(): Sets occupation flag to prevent premature recycling

   This pattern has been thoroughly tested and prevents the memory audit
   issues that previously caused crashes in goto wilderness navigation.
 */

#include <math.h>
#include <gd.h>

#include "perlin.h"
#include "conf.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/utils.h"
#include "core/comm.h"
#include "core/db.h"
#include "core/constants.h"
#include "events/mud_event.h"
#include "wilderness.h"
#include "kdtree.h"

#include "database/mysql.h"
#include "desc_engine.h"


struct kdtree *kd_wilderness_rooms = NULL;

int wild_waterline = 128;

static char wilderness_name[] = "The Wilderness of Luminari";
static char wilderness_desc[] = "The wilderness extends in all directions.";

#define WILDERNESS_MAP_BUFFER_SIZE 65536

/* \t= changes a color to be BACKGROUND. */
struct wild_map_info_type wild_map_info[] = {
    /* 0 */
    {SECT_INSIDE, ".", "\tn\t[u65294/.]\tn", {NULL}, {NULL}},
    {SECT_CITY, "C", "\tw\t[u127984/C]\tn", {NULL}, {NULL}},
    {SECT_FIELD,
     ",",
     "\tg\t[u65292],\tn",
     {NULL},
     {"\t[F120]\t[u65292],\tn", "\t[F121]\t[u65292],\tn", "\t[F130]\t[u65292],\tn",
      "\t[F131]\t[u65292],\tn"}},
    {SECT_FOREST,
     "Y",
     "\tG\t[u127795/Y]\tn",
     {NULL},
     {"\t[f020]\t[u127795/Y]\tn", "\t[f030]\t[u127795/Y]\tn", "\t[f040]\t[u127795/Y]\tn",
      "\t[f050]\t[u127795/Y]\tn"}},
    {SECT_HILLS, "n", "\ty\t[u65358]\t[u65358/n]\tn", {NULL}, {NULL}},
    /* 5 */
    {SECT_MOUNTAIN, "^", "\tw\t[u127956/^]\tn", {NULL}, {NULL}},
    {SECT_WATER_SWIM, "~", "\tB\t[u65374/~]\tn", {NULL}, {NULL}},
    {SECT_WATER_NOSWIM, "=", "\tb\t[u65309/=]\tn", {NULL}, {NULL}},
    {SECT_FLYING, "^", "\tC\t[u65342/^]\tn", {NULL}, {NULL}},
    {SECT_UNDERWATER, "U", "\tb\t[u65333/U]\tn", {NULL}, {NULL}},
    /* 10 */
    {SECT_ZONE_START, "X", "\tR\t[u65336/X]\tn", {NULL}, {NULL}},
    {SECT_ROAD_NS,
     "|",
     "\tD\t[u65372]\t[u65372/|]\tn",
     {NULL},
     {NULL}}, /* This is somewhat obsolete. */
    {SECT_ROAD_EW,
     "-",
     "\tD\t[u65293]\t[u65293/-]\tn",
     {NULL},
     {NULL}}, /* This is somewhat obsolete. */
    {SECT_ROAD_INT,
     "+",
     "\tD\t[u65291]\t[u65291/+]\tn",
     {NULL},
     {NULL}}, /* This is somewhat obsolete. */
    {SECT_DESERT, ".", "\tY\t[u65294]\t[u65294/.]\tn", {NULL}, {NULL}},
    /* 15 */
    {SECT_OCEAN, "~", "\tb\t[u65374/~]\tn", {NULL}, {NULL}},
    {SECT_MARSHLAND, ",", "\tM\t[u65292]\t[u65292/,]\tn", {NULL}, {NULL}},
    {SECT_HIGH_MOUNTAIN, "^", "\tW\t[u127956/^]\tn", {NULL}, {NULL}},
    {SECT_PLANES, ".", "\tM\t[u65294/.]\tn", {NULL}, {NULL}},
    {SECT_UD_WILD, "Y", "\tM\t[u65337/Y]\tn", {NULL}, {NULL}},
    /* 20 */
    {SECT_UD_CITY, "C", "\tm\t[u65315/C]\tn", {NULL}, {NULL}},
    {SECT_UD_INSIDE, ".", "\tm\t[u65294/.]\tn", {NULL}, {NULL}},
    {SECT_UD_WATER, "~", "\tm\t[u65374/~]\tn", {NULL}, {NULL}},
    {SECT_UD_NOSWIM, "=", "\tM\t[u65309/=]\tn", {NULL}, {NULL}},
    {SECT_UD_NOGROUND, "^", "\tm\t[u65342/^]\tn", {NULL}, {NULL}},
    /* 25 */
    {SECT_LAVA, ".", "\tR\t[u65294]\t[u65294/.]\tn", {NULL}, {NULL}},
    {SECT_D_ROAD_NS,
     "|",
     "\ty\t[u65372]\t[u65372/|]\tn",
     {NULL},
     {NULL}}, /* This is somewhat obsolete. */
    {SECT_D_ROAD_EW,
     "-",
     "\ty\t[u65293]\t[u65293/-]\tn",
     {NULL},
     {NULL}}, /* This is somewhat obsolete. */
    {SECT_D_ROAD_INT,
     "+",
     "\ty\t[u65291]\t[u65291/+]\tn",
     {NULL},
     {NULL}}, /* This is somewhat obsolete. */
    {SECT_CAVE, "C", "\tD\t[u65315]\t[u65315/C]\tn", {NULL}, {NULL}},
    /* 30 */
    {SECT_JUNGLE, "&", "\tg\t[u127796/&]\tn", {NULL}, {NULL}},
    {SECT_TUNDRA, ".", "\tW\t[u65294/.]\tn", {NULL}, {NULL}},
    {SECT_TAIGA, "A", "\tg\t[u127794/A]\tn", {NULL}, {NULL}},
    {SECT_BEACH, ":", "\ty\t[u65306]\t[u65306/:]\tn", {NULL}, {NULL}},
    {SECT_SEAPORT, "S", "\tR\t[u65336/S]\tn", {NULL}, {NULL}},
    {SECT_INSIDE_ROOM, "*", "\ty\t[u65306]\t[u65306/*]\tn", {NULL}, {NULL}},
    {SECT_RIVER, "~", "\tB\t[u65374/~]\tn", {NULL}, {NULL}},

    {-1, "", "", {NULL}, {NULL}}, /* RESERVED, NUM_ROOM_SECTORS */
};

/* Initialize the kd-tree that indexes the static rooms of the wilderness.
 * This procedure can be used to do whatever initialization is needed,
 * but be aware that it is run whenever a room is added or deleted from
 * the wilderness zone. */
void initialize_wilderness_lists()
{
  int i;
  double loc[2];
  room_vnum *rm;

  if (kd_wilderness_rooms != NULL)
    kd_free(kd_wilderness_rooms);

  kd_wilderness_rooms = kd_create(2);

  /* Set destructor to free the room_rnum pointers when the tree is destroyed */
  kd_data_destructor(kd_wilderness_rooms, free);

  /* The +1 for the initializer is so that the 'magic' room is not
   * included in the index. */
  for (i = WILD_ROOM_VNUM_START + 1; i < WILD_DYNAMIC_ROOM_VNUM_START; i++)
  {
    if (real_room(i) != NOWHERE)
    {
      CREATE(rm, room_rnum, 1);
      *rm = real_room(i);
      loc[0] = world[real_room(i)].coords[0];
      loc[1] = world[real_room(i)].coords[1];

      kd_insert(kd_wilderness_rooms, loc, rm);
    }
  }
}

/* Get the value of the radial/box gradient at the specified (x,y) coordinate. */
static double get_radial_gradient(int x, int y)
{
  int cx, cy;
  int xsize = WILD_X_SIZE;
  int xdist, ydist;
  double dist = WILD_X_SIZE;
  double distrec = WILD_X_SIZE;

  int box;

  /* Find the gradiant at point (x,y) on the wilderness map.
   * (x,y) can be from (-WILD_X_SIZE, -WILD_Y_SIZE) to
   * (WILD_X_SIZE, WILD_Y_SIZE).  This region is divided up into
   * several bounding boxes that determine where the continents should
   * roughly appear. */

  /* Bounding boxes are stored as [ll_x, lly, ur_x, ur_y] arrays. */
  int bounding_boxes[1][4] = {{-1024, -1024, 1024, 1024}};

  for (box = 0; box < 1; box++)
  {
    if (((x > bounding_boxes[box][0]) && (x <= bounding_boxes[box][2])) &&
        ((y > bounding_boxes[box][1]) && (y <= bounding_boxes[box][3])))
    {
      /* We are within this bounding box. */
      xsize = (bounding_boxes[box][2] - bounding_boxes[box][0]);
      /* bounding box height calculation omitted */

      /* Get distance to the edges of the bounding box. */
      xdist = MIN(x - bounding_boxes[box][0], bounding_boxes[box][2] - x);
      ydist = MIN(y - bounding_boxes[box][1], bounding_boxes[box][3] - y);

      dist = MIN(xdist, ydist);

      /* Invert dist */
      dist = xsize / 8.0 - dist;

      if (dist < 0)
        dist = 0;

      distrec = (double)(dist / (xsize / 8.0));

      cx = (bounding_boxes[box][0] + bounding_boxes[box][2]) / 2;
      cy = (bounding_boxes[box][1] + bounding_boxes[box][3]) / 2;

      dist = sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy));

      dist = dist - (xsize / 2.0 - (xsize / 16.0));
      if (dist < 0)
        dist = 0;

      /* Add some noise */
      dist *= ((PerlinNoise1D(NOISE_MATERIAL_PLANE_ELEV, dist / 256.0, 2, 2, 1) + 1) / 2.0);

      dist = (double)(dist / (xsize / 16.0));
      return 1.0 - ((dist + 2 * distrec) / 3.0);
    }
  }
  return 0;
}

int get_elevation(int map, int x, int y)
{
  double trans_x;
  double trans_y;
  double result;
  double dist;

  trans_x = x / (double)(WILD_X_SIZE / 2.0);
  trans_y = y / (double)(WILD_Y_SIZE / 2.0);

  result = PerlinNoise2D(map, trans_x, trans_y, 2.0, 2.0, 16);

  /* Compress the data a little, makes better mountains. */
  result = (result > .8 ? .8 : result);
  result = (result < -.8 ? -.8 : result);

  /* Normalize between -1 and 1 */
  result = (result) / .8;

  /* Used ridged perlin. */
  result = 1 - (result < 0 ? -result : result);

  /* Attenuate. */
  result *= result;
  result *= result;

  trans_x = x / (double)(WILD_X_SIZE / 8.0);
  trans_y = y / (double)(WILD_Y_SIZE / 8.0);

  /* get the distortion */
  dist = PerlinNoise2D(NOISE_MATERIAL_PLANE_ELEV_DIST, trans_x, trans_y, 1.5, 2.0, 16);

  /* Take a weighted average, normalize over [0..1] */
  result = ((result + dist) + 1) / 3.0;

  /* Apply the radial gradient. */
  result *= get_radial_gradient(x, y);

  return (int)(255 * result);
}

/* Get elevation with region modifications but maintaining wilderness scale (0-255) */
int get_modified_elevation(int x, int y)
{
  /* Get base elevation from noise layer (0-255 scale) */
  int base_elevation = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y);

/* Apply region elevation modifiers if regions are loaded */
#ifdef REGION_EFFECTS_ENABLED
  if (region_table)
  {
    int region_id = get_region_id(x, y);
    if (region_id > 0 && region_id < top_of_region_table)
    {
      struct region_data *region = &region_table[region_id];
      if (region && region->elevation_modifier != 0)
      {
        base_elevation += region->elevation_modifier;

        /* Clamp to wilderness scale bounds */
        if (base_elevation > 255)
          base_elevation = 255;
        if (base_elevation < 0)
          base_elevation = 0;
      }
    }
  }
#endif

/* Future: Apply region effects that might modify elevation */
/* This is a placeholder for the upcoming region effects system */
#ifdef FUTURE_REGION_EFFECTS
  int region_elevation_effect = get_region_elevation_effects(x, y);
  if (region_elevation_effect != 0)
  {
    base_elevation += region_elevation_effect;

    /* Clamp to wilderness scale bounds */
    if (base_elevation > 255)
      base_elevation = 255;
    if (base_elevation < 0)
      base_elevation = 0;
  }
#endif

  return base_elevation;
}

/* Get elevation in meters relative to wilderness sea level */
double get_elevation_relative_sea_level(int x, int y)
{
  /* Get modified elevation in wilderness scale */
  int wilderness_elevation = get_modified_elevation(x, y);

  /* Use the actual waterline from wilderness system as sea level reference */
  int sea_level = wild_waterline; /* Usually 128, but configurable */

  /* Calculate elevation relative to sea level */
  int elevation_above_sea_level = wilderness_elevation - sea_level;

  /* Convert to approximate meters */
  /* Assuming the wilderness scale represents reasonable elevation ranges */
  /* Scale factor: each unit above sea level = ~8 meters (gives ~1000m max height) */
  double meters_above_sea_level = (double)elevation_above_sea_level * 8.0;

  /* Below sea level areas are treated as 0-5m (coastal/underwater) */
  if (meters_above_sea_level < 0.0)
  {
    /* Scale underwater areas to 0-5m depth */
    double depth_ratio = (double)(-elevation_above_sea_level) / (double)sea_level;
    if (depth_ratio > 1.0)
      depth_ratio = 1.0;
    return depth_ratio * 5.0; /* 0-5m above sea level for underwater/coastal */
  }

  return meters_above_sea_level;
}

int get_weather(int x, int y)
{
  double trans_x;
  double trans_y;
  double result;
  double time_base;
  time_t now;

  now = time(NULL);
  time_base = (double)(now % 100000);

  time_base = time_base / (double)(100000.0);
  trans_x = x / (double)(WILD_X_SIZE / 1.0);
  trans_y = y / (double)(WILD_Y_SIZE / 1.0);

  result =
      PerlinNoise3D(NOISE_WEATHER, trans_x * 50.0, trans_y * 50.0, time_base * 100, 2.0, 2.0, 8);

  result = (result + 1) / 2.0;
  //log("DEBUG: Weather - %f %f %f %f", trans_x, trans_y, time_base, result);

  return (int)(255 * result);
}

int get_moisture(int map, int x, int y)
{
  double trans_x;
  double trans_y;
  double result;

  trans_x = x / (double)(WILD_X_SIZE / 8.0);
  trans_y = y / (double)(WILD_Y_SIZE / 8.0);

  result = PerlinNoise2D(map, trans_x, trans_y, 1.5, 2.0, 8);

  /* Normalize over 0..1 */
  result = (result + 1) / 2.0;

  return (int)(255 * result);
}

int get_temperature(int map, int x, int y)
{
  /* This is a gradient in the y direction, modified
   * by terrain height. */

  int max_temp = 35;
  int min_temp = -30;
  int dist = 0;
  int equator = 0; /* Y coord of the equator */
  int temp;

  double pct; /* percentage value, used to calulate gradient. */

  /* Find the absolute value of the distance of y to the equator. */
  dist = abs(y - equator);

  /* calculate the gradiant. */
  pct = (double)(dist / (double)(WILD_Y_SIZE - equator));

  /* Return the temp. */
  temp = (int)((max_temp - (max_temp - min_temp) * pct) -
               /* NOLINTNEXTLINE(bugprone-integer-division) -- terrain depends on this rounding */
               (MAX((int)(1.5 * get_elevation(map, x, y) - WATERLINE), 0)) / 10);

  return temp;
}

/*
 * Get comprehensive elevation that accounts for base noise layer,
 * region modifications, and future region effects.
 * This is the authoritative elevation function for all systems.
 */
int get_comprehensive_elevation(int x, int y, zone_rnum zone)
{
  int base_elevation, modified_elevation;
  struct region_list *regions_value = NULL;
  struct region_list *curr_region = NULL;

  /* Get base elevation from noise layer */
  base_elevation = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y);
  modified_elevation = base_elevation;

  /* Only check for region modifications if we have a valid zone */
  if (zone != NOWHERE)
  {
    /* Get enclosing regions to check for elevation modifications */
    regions_value = get_enclosing_regions(zone, x, y);

    /* Apply region-based elevation modifications */
    for (curr_region = regions_value; curr_region != NULL; curr_region = curr_region->next)
    {
      /* Check if region_table is valid and rnum is within bounds */
      if (region_table && curr_region->rnum <= top_of_region_table)
      {
        switch (region_table[curr_region->rnum].region_type)
        {
        case REGION_SECTOR_TRANSFORM:
          /* This type of region modifies elevation directly */
          modified_elevation += region_table[curr_region->rnum].region_props;
          break;
        case REGION_GEOGRAPHIC:
        case REGION_ENCOUNTER:
        case REGION_SECTOR:
        default:
          /* These region types don't directly modify elevation (yet) */
          /* Future enhancement: Add REGION_ELEVATION type for direct elevation effects */
          break;
        }

        /* Future enhancement: Check for database-driven region effects on elevation */
        /* This could include things like:
                 * - Magical elevation alterations
                 * - Tectonic activity zones
                 * - Sea level changes in coastal regions
                 * - Volcanic activity affecting terrain height
                 */
      }
    }

    /* Free the region list */
    if (regions_value)
    {
      struct region_list *temp;
      while (regions_value)
      {
        temp = regions_value;
        regions_value = regions_value->next;
        free(temp);
      }
    }
  }

  /* Ensure elevation stays within valid bounds */
  if (modified_elevation < 0)
    modified_elevation = 0;
  if (modified_elevation > 255)
    modified_elevation = 255;

  return modified_elevation;
}

#define WILD_MAP_CACHE_SLOTS 16
#define WILD_MAP_CACHE_MAX_DIM 41

struct wild_map_cache_entry
{
  bool valid;
  int xsize;
  int ysize;
  int center_x;
  int center_y;
  time_t last_accessed;
  struct wild_map_tile tiles[WILD_MAP_CACHE_MAX_DIM][WILD_MAP_CACHE_MAX_DIM];
};

static struct wild_map_cache_entry wild_map_cache[WILD_MAP_CACHE_SLOTS];

void wild_map_cache_invalidate(void)
{
  memset(wild_map_cache, 0, sizeof(wild_map_cache));
}

/*
 * Generate a height map centered on center_x and center_y.
 */
void get_map(int xsize, int ysize, int center_x, int center_y, struct wild_map_tile **map)
{
  int x, y;
  int x_offset, y_offset;
  int trans_x, trans_y;
  int i_slot, slot, oldest_slot;
  time_t oldest_time;

  /* Below is for looking up static rooms. */
  room_rnum *room;
  double loc[2], pos[2];
  void *set;

  if (xsize <= WILD_MAP_CACHE_MAX_DIM && ysize <= WILD_MAP_CACHE_MAX_DIM)
  {
    slot = -1;
    for (i_slot = 0; i_slot < WILD_MAP_CACHE_SLOTS; i_slot++)
    {
      if (wild_map_cache[i_slot].valid && wild_map_cache[i_slot].xsize == xsize &&
          wild_map_cache[i_slot].ysize == ysize && wild_map_cache[i_slot].center_x == center_x &&
          wild_map_cache[i_slot].center_y == center_y)
      {
        slot = i_slot;
        break;
      }
    }

    if (slot >= 0)
    {
      wild_map_cache[slot].last_accessed = time(NULL);
      for (y = 0; y < ysize; y++)
      {
        for (x = 0; x < xsize; x++)
        {
          map[x][y] = wild_map_cache[slot].tiles[x][y];
        }
      }
      return;
    }
  }

  x_offset = (center_x - ((xsize - 1) / 2));
  y_offset = (center_y - ((ysize - 1) / 2));

  /* map MUST be big enough! */
  for (y = 0; y < ysize; y++)
  {
    for (x = 0; x < xsize; x++)
    {
      map[x][y].vis = 0;
      map[x][y].sector_type =
          get_sector_type(get_elevation(NOISE_MATERIAL_PLANE_ELEV, x + x_offset, y + y_offset),
                          get_temperature(NOISE_MATERIAL_PLANE_ELEV, x + x_offset, y + y_offset),
                          get_moisture(NOISE_MATERIAL_PLANE_MOISTURE, x + x_offset, y + y_offset));
      map[x][y].glyph = NULL;
      map[x][y].num_regions = 0;
      map[x][y].weather = get_weather(x + x_offset, y + y_offset);

      /* Map should reflect changes from regions */
      struct region_list *regions_value = NULL;
      struct region_list *curr_region = NULL;
      struct path_list *paths = NULL;
      struct path_list *curr_path = NULL;

      /* Get the enclosing regions. */
      regions_value = get_enclosing_regions(real_zone(WILD_ZONE_VNUM), x + x_offset, y + y_offset);
      paths = get_enclosing_paths(real_zone(WILD_ZONE_VNUM), x + x_offset, y + y_offset);
      //log("-> MAP: Processing location (%d, %d)", x + x_offset, y + y_offset);
      /* Override default values with region-based values. */
      for (curr_region = regions_value; curr_region != NULL; curr_region = curr_region->next)
      {
        /* Add this region to the tile's region list */
        if (map[x][y].num_regions < 24)
        {
          map[x][y].regions[map[x][y].num_regions] = curr_region->rnum;
          map[x][y].num_regions++;
        }

        /* Check if region_table is valid and rnum is within bounds */
        if (!region_table || curr_region->rnum > top_of_region_table)
        {
          log("SYSERR: Invalid region rnum %" PRI_IDX " in get_map_elev", curr_region->rnum);
          continue;
        }

        switch (region_table[curr_region->rnum].region_type)
        {
        case REGION_SECTOR:
          map[x][y].sector_type = region_table[curr_region->rnum].region_props;
          //log("  -> MAP: Changing (%d, %d) to sector : %d", x + x_offset, y + y_offset, region_table[curr_region->rnum].region_props);
          break;
        case REGION_SECTOR_TRANSFORM:
        case REGION_GEOGRAPHIC:
        case REGION_ENCOUNTER:
        default:
          break;
        }
      }

      /* Override default values with path-based values. */
      for (curr_path = paths; curr_path != NULL; curr_path = curr_path->next)
      {
        //if (curr_path->rnum != NOWHERE) /*added by zusuk*/
        switch (path_table[curr_path->rnum].path_type)
        {
        case PATH_ROAD:
        case PATH_DIRT_ROAD:
        case PATH_RIVER:
          map[x][y].sector_type = path_table[curr_path->rnum].path_props;
          map[x][y].glyph = path_table[curr_path->rnum].glyphs[curr_path->glyph_type];
          break;
        default:
          break;
        }
      }

      /* Check if the sector type has variant glyphs */
      if (wild_map_info[map[x][y].sector_type].variant_disp[0])
      {
        if (map[x][y].sector_type == SECT_FIELD || map[x][y].sector_type == SECT_MOUNTAIN ||
            map[x][y].sector_type == SECT_HIGH_MOUNTAIN ||
            map[x][y].sector_type == SECT_WATER_NOSWIM || map[x][y].sector_type == SECT_OCEAN)
          map[x][y].glyph = wild_map_info[map[x][y].sector_type]
                                .variant_disp[get_elevation(NOISE_MATERIAL_PLANE_MOISTURE,
                                                            x + x_offset, y + y_offset) %
                                              NUM_VARIANT_GLYPHS];
        else
          map[x][y].glyph = wild_map_info[map[x][y].sector_type]
                                .variant_disp[get_moisture(NOISE_MATERIAL_PLANE_MOISTURE,
                                                           x + x_offset, y + y_offset) %
                                              NUM_VARIANT_GLYPHS];
      }

      /* Free the region and path lists after use */
      free_region_list(regions_value);
      free_path_list(paths);
    }
  }

  /* use the kd_wilderness_rooms kd-tree index to look up the nearby rooms */
  loc[0] = center_x;
  loc[1] = center_y;
  /* NOLINTNEXTLINE(bugprone-integer-division) -- whole-tile radius, matching x_offset above */
  set = kd_nearest_range(kd_wilderness_rooms, loc, ((xsize - 1) / 2) + 1);

  while (!kd_res_end(set))
  {
    room = (room_rnum *)kd_res_item(set, pos);

    /* Sanity check. */
    trans_x = MAX(0, MIN((int)pos[0] - x_offset, xsize));
    trans_y = MAX(0, MIN((int)pos[1] - y_offset, ysize));

    if ((trans_x < xsize) && (trans_y < ysize))
    {
      // log ("Altering room (%f, %f) based on kd-tree index!\r\n", pos[0], pos[1]);
      map[trans_x][trans_y].sector_type = world[*room].sector_type;
      map[trans_x][trans_y].glyph = NULL;
    }
    /* go to the next entry */
    kd_res_next(set);
  }

  kd_res_free(set);

  if (xsize <= WILD_MAP_CACHE_MAX_DIM && ysize <= WILD_MAP_CACHE_MAX_DIM)
  {
    oldest_slot = 0;
    oldest_time = wild_map_cache[0].last_accessed;
    for (i_slot = 0; i_slot < WILD_MAP_CACHE_SLOTS; i_slot++)
    {
      if (!wild_map_cache[i_slot].valid)
      {
        oldest_slot = i_slot;
        break;
      }
      if (wild_map_cache[i_slot].last_accessed < oldest_time)
      {
        oldest_time = wild_map_cache[i_slot].last_accessed;
        oldest_slot = i_slot;
      }
    }

    wild_map_cache[oldest_slot].valid = TRUE;
    wild_map_cache[oldest_slot].xsize = xsize;
    wild_map_cache[oldest_slot].ysize = ysize;
    wild_map_cache[oldest_slot].center_x = center_x;
    wild_map_cache[oldest_slot].center_y = center_y;
    wild_map_cache[oldest_slot].last_accessed = time(NULL);
    for (y = 0; y < ysize; y++)
    {
      for (x = 0; x < xsize; x++)
      {
        wild_map_cache[oldest_slot].tiles[x][y] = map[x][y];
      }
    }
  }
}

/* Get the sector type based on the three variables -
 *   elevation - given by the heightmap
 *   temperature - given by the temperature gradient
 *   moisture - given by the moisture map
 */
int get_sector_type(int elevation, int temperature, int moisture)
{
  int waterline = wild_waterline;

  /* Water */
  if (elevation < waterline)
  {
    if (elevation > waterline - SHALLOW_WATER_THRESHOLD)
    {
      return SECT_WATER_SWIM;
    }
    else
    {
      return SECT_OCEAN;
    }
  }
  else
  {
    /* Do we have marshes along the water or beach? */
    if (elevation < waterline + COASTLINE_THRESHOLD)
    {
      if ((moisture > 180) && (temperature > 8))
        return SECT_MARSHLAND;
      else
        return SECT_BEACH;
    }
    else if (elevation < waterline + PLAINS_THRESHOLD)
    {
      if ((moisture > 180) && (temperature > 8))
        return SECT_MARSHLAND;
      else if (temperature < 8)
        return SECT_TUNDRA;
      else if ((temperature > 25) && (moisture < 80))
        return SECT_DESERT;
      else
        return SECT_FIELD;
    }
    else if (elevation > 255 - HIGH_MOUNTAIN_THRESHOLD)
    {
      return SECT_HIGH_MOUNTAIN;
    }
    else if (elevation > 255 - MOUNTAIN_THRESHOLD)
    {
      return SECT_MOUNTAIN;
    }
    else if (elevation > 255 - HILL_THRESHOLD)
    {
      if ((temperature < 10) && (moisture > 128))
        return SECT_TAIGA;
      else
        return SECT_HILLS;
    }
    else
    {
      if (temperature < 10)
        return SECT_TAIGA;
      else if ((temperature > 18) && (moisture > 180))
        return SECT_JUNGLE;
      else
        return SECT_FOREST;
    }
  }
}

/* Get the sector type, modified by regions and paths. */
int get_modified_sector_type(zone_rnum zone, int x, int y)
{
  struct region_list *regions_value = NULL;
  struct region_list *curr_region = NULL;
  struct path_list *paths = NULL;
  struct path_list *curr_path = NULL;
  int sector_type;
  int elev, temp, mois;

  /* Get the enclosing regions. */
  regions_value = get_enclosing_regions(zone, x, y);
  /* Get the enclosing paths. */
  paths = get_enclosing_paths(zone, x, y);

  elev = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y);
  temp = get_temperature(NOISE_MATERIAL_PLANE_ELEV, x, y);
  mois = get_moisture(NOISE_MATERIAL_PLANE_MOISTURE, x, y);

  sector_type = get_sector_type(elev, temp, mois);

  /* Override default values with region-based values. */
  for (curr_region = regions_value; curr_region != NULL; curr_region = curr_region->next)
  {
    /* Check if region_table is valid and rnum is within bounds */
    if (!region_table || curr_region->rnum > top_of_region_table)
    {
      log("SYSERR: Invalid region rnum %" PRI_IDX " in assign_wilderness_room", curr_region->rnum);
      continue;
    }

    switch (region_table[curr_region->rnum].region_type)
    {
    case REGION_GEOGRAPHIC:
      break;
    case REGION_SECTOR:
      sector_type = region_table[curr_region->rnum].region_props;
      break;
    case REGION_SECTOR_TRANSFORM:
      elev += region_table[curr_region->rnum].region_props;
      sector_type = get_sector_type(elev, temp, mois);
      break;
    case REGION_ENCOUNTER:
    default:
      break;
    }
  }

  /* Override default values with path-based values. */
  for (curr_path = paths; curr_path != NULL; curr_path = curr_path->next)
  {
    if (curr_path->rnum != NOWHERE)
    { /*added by zusuk*/
      switch (path_table[curr_path->rnum].path_type)
      {
      case PATH_ROAD:
      case PATH_DIRT_ROAD:
      case PATH_RIVER:
        sector_type = path_table[curr_path->rnum].path_props;
        break;
      default:
        break;
      }
    }
  }

  /* Free the region and path lists before returning */
  free_region_list(regions_value);
  free_path_list(paths);

  return sector_type;
}

room_rnum find_static_room_by_coordinates(int x, int y)
{
  double loc[2], pos[2];
  void *set;
  room_rnum *room;

  /* Before the wilderness index is built there are no static rooms to find. */
  if (kd_wilderness_rooms == NULL)
  {
    return NOWHERE;
  }

  /* use the kd_wilderness_rooms kd-tree index to look up the room at (x, y) */
  loc[0] = (double)x;
  loc[1] = (double)y;

  set = kd_nearest_range(kd_wilderness_rooms, loc, 0.5);
  while (!kd_res_end(set))
  {
    room = (room_rnum *)kd_res_item(set, pos);
    kd_res_free(set); /* Free the result set before returning */
    return *room;
  }
  kd_res_free(set); /* Free the result set if no results found */
  return NOWHERE;
}

/* Function to retreive a room based on coordinates.  The coordinates are
 * stored in a wrapper, struct wild_room_data, that contains a coordinate
 * vector and a pointer to struct room_data (the actual room!). */
room_rnum find_room_by_coordinates(int x, int y)
{
  int i = 0;
  room_rnum room = NOWHERE;

  if ((room = find_static_room_by_coordinates(x, y)) != NOWHERE)
  {
    return room;
  }
  /* Check the dynamic rooms. */
  for (i = WILD_DYNAMIC_ROOM_VNUM_START;
       (i <= WILD_DYNAMIC_ROOM_VNUM_END) && (real_room(i) != NOWHERE); i++)
  {
    if ((ROOM_FLAGGED(real_room(i), ROOM_OCCUPIED)) && (world[real_room(i)].coords[X_COORD] == x) &&
        (world[real_room(i)].coords[Y_COORD] == y))
    {
      /* Match */
      return real_room(i);
    }
  }

  /* No rooms currently allocated for (x,y), so allocate one. */
  //  if((room = find_available_wilderness_room()) == NOWHERE)
  //    return NOWHERE; /* No rooms available. */

  //  assign_wilderness_room(room, x, y);

  return room;
}

room_rnum find_available_wilderness_room()
{
  int i = 0;

  for (i = WILD_DYNAMIC_ROOM_VNUM_START; i <= WILD_DYNAMIC_ROOM_VNUM_END; i++)
  {
    /* Skip gaps. */
    if (real_room(i) == NOWHERE)
      continue;

    if (!ROOM_FLAGGED(real_room(i), ROOM_OCCUPIED))
    {
      /* Here is our room. */
      return real_room(i);
    }
  }
  /* If we get here, there is a problem. */
  return NOWHERE;
}

/*
 * CRITICAL MEMORY MANAGEMENT FUNCTION: assign_wilderness_room()
 *
 * This function handles memory for wilderness room names and descriptions.
 * MEMORY AUDIT SAFETY NOTES:
 *
 * 1. DEFAULT BEHAVIOR: Rooms start with static string pointers (wilderness_name/wilderness_desc)
 * 2. DYNAMIC OVERRIDES: Regions/paths can replace these with strdup() allocations
 * 3. SAFE FREE PATTERN: Always check pointer != static_string before free()
 * 4. NO LEAKS: Previous dynamic strings are freed before replacement
 * 5. NO CRASHES: Static strings are never freed
 *
 * This pattern prevents both memory leaks and double-free crashes.
 * Future modifications must maintain these safety checks.
 */
void free_wilderness_room_strings(struct room_data *room)
{
  if (room == NULL)
    return;

  if (room->name != NULL && room->name != wilderness_name)
    free(room->name);
  if (room->description != NULL && room->description != wilderness_desc)
    free(room->description);

  room->name = NULL;
  room->description = NULL;
}

void assign_wilderness_room(room_rnum room, int x, int y)
{
  /* Set defaults */

  /* MEMORY MANAGEMENT: Static string constants for default wilderness content.
   * These are NOT dynamically allocated and must NEVER be freed.
   * The room name/description pointers will point to these static strings
   * by default, and only get replaced with dynamically allocated strings
   * when regions or paths override them.
   *
   * CRITICAL: Always check against these pointers before calling free()
   * to prevent crashes from attempting to free static memory.
   */
  struct region_list *regions_value = NULL;
  struct region_list *curr_region = NULL;
  struct path_list *paths = NULL;
  struct path_list *curr_path = NULL;

  if (room == NOWHERE)
  { /* This is not a room! */
    log("SYSERR: Attempted to assign NOWHERE as a new wilderness location at (%d, %d)", x, y);
    return;
  }

  /* Here we will set the coordinates, build the descriptions, set the exits, sector type, etc. */
  world[room].coords[0] = x;
  world[room].coords[1] = y;
  world[room].wilderness_coordinates_set = true;

  /* Get the enclosing regions. */
  regions_value = get_enclosing_regions(GET_ROOM_ZONE(room), x, y);
  /* Get the enclosing paths. */
  paths = get_enclosing_paths(GET_ROOM_ZONE(room), x, y);

  /* MEMORY MANAGEMENT: Safe cleanup of existing room strings.
   * Only free if the pointer exists AND is not pointing to our static strings.
   * This prevents double-free errors and crashes from freeing static memory.
   */
  free_wilderness_room_strings(&world[room]);

  /* MEMORY MANAGEMENT: Assign default static strings.
   * These pointers now point to static memory, not dynamic allocations.
   * They will only be replaced by dynamically allocated strings if
   * regions or paths override them below.
   */
  world[room].name = wilderness_name;
  world[room].sector_type = get_sector_type(get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y),
                                            get_temperature(NOISE_MATERIAL_PLANE_ELEV, x, y),
                                            get_moisture(NOISE_MATERIAL_PLANE_MOISTURE, x, y));

  /* Override default values with region-based values. */
  for (curr_region = regions_value; curr_region != NULL; curr_region = curr_region->next)
  {
    /* Check if region_table is valid and rnum is within bounds */
    if (!region_table || curr_region->rnum > top_of_region_table)
    {
      log("SYSERR: Invalid region rnum %" PRI_IDX " in assign_wilderness_room", curr_region->rnum);
      continue;
    }

    switch (region_table[curr_region->rnum].region_type)
    {
    case REGION_GEOGRAPHIC:
      /* MEMORY MANAGEMENT: Safe replacement with region name.
       * First safely free existing string (if dynamic), then allocate new string.
       * The check against wilderness_name prevents freeing static memory.
       * strdup() creates a new dynamic allocation that MUST be freed later.
       */
      if (world[room].name && world[room].name != wilderness_name)
        free(world[room].name);
      world[room].name = strdup(region_table[curr_region->rnum].name);
      break;
    case REGION_SECTOR:
      world[room].sector_type = region_table[curr_region->rnum].region_props;
      break;
    case REGION_SECTOR_TRANSFORM:
    case REGION_ENCOUNTER:
    default:
      break;
    }
  }
  /* Override default values with path-based values. */
  for (curr_path = paths; curr_path != NULL; curr_path = curr_path->next)
  {
    if (curr_path->rnum != NOWHERE)
    { /*added by zusuk*/
      switch (path_table[curr_path->rnum].path_type)
      {
      case PATH_ROAD:
      case PATH_DIRT_ROAD:
      case PATH_RIVER:
        /* MEMORY MANAGEMENT: Safe replacement with path name.
         * First safely free existing string (if dynamic), then allocate new string.
         * The check against wilderness_name prevents freeing static memory.
         * strdup() creates a new dynamic allocation that MUST be freed later.
         */
        if (world[room].name && world[room].name != wilderness_name)
          free(world[room].name);
        world[room].name = strdup(path_table[curr_path->rnum].name);
        world[room].sector_type = path_table[curr_path->rnum].path_props;
        break;
      default:
        break;
      }
    }
  }

  /* MEMORY MANAGEMENT: Assign default static description.
   * This points to static memory and should not be freed.
   * If dynamic description assignment is added later, ensure proper
   * memory management with static pointer checks like wilderness_name.
   */
  world[room].description = wilderness_desc;

  /* Free the region and path lists after use */
  free_region_list(regions_value);
  free_path_list(paths);
}

/**
 * Reserve a dynamic wilderness room while a character or object uses it.
 *
 * The occupancy event releases the room after its last character, object, or
 * room effect leaves. Callers that place persistent objects must mark the room
 * just as character placement does, or the allocator can reuse a live room.
 */
void mark_wilderness_room_occupied(room_rnum room)
{
  if (room == NOWHERE || room > top_of_world || !IS_DYNAMIC(room))
  {
    return;
  }

  SET_BIT_AR(ROOM_FLAGS(room), ROOM_OCCUPIED);
  if (!room_has_mud_event(&world[room], eCHECK_OCCUPIED))
  {
    NEW_EVENT(eCHECK_OCCUPIED, &world[room].number, NULL, (long)10 RL_SEC);
  }
}

static void line_vis(struct wild_map_tile **map, int x, int y, int x2, int y2)
{
  int i = 0;
  int visibility = 10;
  int orig_x = x, orig_y = y;

  int w = x2 - x;
  int h = y2 - y;
  int dx1 = 0, dy1 = 0, dx2 = 0, dy2 = 0;
  if (w < 0)
    dx1 = -1;
  else if (w > 0)
    dx1 = 1;
  if (h < 0)
    dy1 = -1;
  else if (h > 0)
    dy1 = 1;
  if (w < 0)
    dx2 = -1;
  else if (w > 0)
    dx2 = 1;
  int longest = abs(w);
  int shortest = abs(h);
  if (!(longest > shortest))
  {
    longest = abs(h);
    shortest = abs(w);
    if (h < 0)
      dy2 = -1;
    else if (h > 0)
      dy2 = 1;
    dx2 = 0;
  }
  int numerator = longest >> 1;
  for (i = 0; i <= longest; i++)
  {
    /* Here is where we check transparency. */
    switch (map[x][y].sector_type)
    {
    case SECT_MOUNTAIN:
      visibility -= 3;
      break;
    case SECT_HIGH_MOUNTAIN:
      visibility = 1;
      break;
    case SECT_JUNGLE:
      visibility -= 2;
      break;
    case SECT_FOREST:
    case SECT_TAIGA:
      visibility -= 1;
      break;
    case SECT_HILLS:
      visibility -= 3;
      break;
    default:
      break;
    }

    if (round(sqrt(((double)x - (double)orig_x) * ((double)x - (double)orig_x) +
                   ((double)y - (double)orig_y) * ((double)y - (double)orig_y))) <=
        (visibility + 1))
      map[x][y].vis = 1;
    numerator += shortest;
    if (!(numerator < longest))
    {
      numerator -= longest;
      x += dx1;
      y += dy1;
    }
    else
    {
      x += dx2;
      y += dy2;
    }
  }
}

/* Get ASCII-only wilderness symbol with color codes for guaranteed alignment */
static char *get_ascii_wilderness_symbol(int sector_type)
{
  static char ascii_buffer[16];

  switch (sector_type)
  {
  case SECT_INSIDE:
    strlcpy(ascii_buffer, "\tn.\tn", sizeof(ascii_buffer));
    break;
  case SECT_CITY:
    strlcpy(ascii_buffer, "\twC\tn", sizeof(ascii_buffer));
    break;
  case SECT_FIELD:
    strlcpy(ascii_buffer, "\tg,\tn", sizeof(ascii_buffer));
    break;
  case SECT_FOREST:
    strlcpy(ascii_buffer, "\tGY\tn", sizeof(ascii_buffer));
    break;
  case SECT_HILLS:
    strlcpy(ascii_buffer, "\tyn\tn", sizeof(ascii_buffer));
    break;
  case SECT_MOUNTAIN:
    strlcpy(ascii_buffer, "\tw^\tn", sizeof(ascii_buffer));
    break;
  case SECT_WATER_SWIM:
    strlcpy(ascii_buffer, "\tB~\tn", sizeof(ascii_buffer));
    break;
  case SECT_WATER_NOSWIM:
    strlcpy(ascii_buffer, "\tb=\tn", sizeof(ascii_buffer));
    break;
  case SECT_FLYING:
    strlcpy(ascii_buffer, "\tC^\tn", sizeof(ascii_buffer));
    break;
  case SECT_UNDERWATER:
    strlcpy(ascii_buffer, "\tbU\tn", sizeof(ascii_buffer));
    break;
  case SECT_ZONE_START:
    strlcpy(ascii_buffer, "\tRX\tn", sizeof(ascii_buffer));
    break;
  case SECT_ROAD_NS:
    strlcpy(ascii_buffer, "\tD|\tn", sizeof(ascii_buffer));
    break;
  case SECT_ROAD_EW:
    strlcpy(ascii_buffer, "\tD-\tn", sizeof(ascii_buffer));
    break;
  case SECT_ROAD_INT:
    strlcpy(ascii_buffer, "\tD+\tn", sizeof(ascii_buffer));
    break;
  case SECT_DESERT:
    strlcpy(ascii_buffer, "\tY.\tn", sizeof(ascii_buffer));
    break;
  case SECT_OCEAN:
    strlcpy(ascii_buffer, "\tb~\tn", sizeof(ascii_buffer));
    break;
  case SECT_MARSHLAND:
    strlcpy(ascii_buffer, "\tM,\tn", sizeof(ascii_buffer));
    break;
  case SECT_HIGH_MOUNTAIN:
    strlcpy(ascii_buffer, "\tW^\tn", sizeof(ascii_buffer));
    break;
  case SECT_PLANES:
    strlcpy(ascii_buffer, "\tM.\tn", sizeof(ascii_buffer));
    break;
  case SECT_UD_WILD:
    strlcpy(ascii_buffer, "\tMY\tn", sizeof(ascii_buffer));
    break;
  case SECT_UD_CITY:
    strlcpy(ascii_buffer, "\tmC\tn", sizeof(ascii_buffer));
    break;
  case SECT_UD_INSIDE:
    strlcpy(ascii_buffer, "\tm.\tn", sizeof(ascii_buffer));
    break;
  case SECT_UD_WATER:
    strlcpy(ascii_buffer, "\tm~\tn", sizeof(ascii_buffer));
    break;
  case SECT_UD_NOSWIM:
    strlcpy(ascii_buffer, "\tM=\tn", sizeof(ascii_buffer));
    break;
  case SECT_UD_NOGROUND:
    strlcpy(ascii_buffer, "\tm^\tn", sizeof(ascii_buffer));
    break;
  case SECT_LAVA:
    strlcpy(ascii_buffer, "\tR.\tn", sizeof(ascii_buffer));
    break;
  case SECT_D_ROAD_NS:
    strlcpy(ascii_buffer, "\ty|\tn", sizeof(ascii_buffer));
    break;
  case SECT_D_ROAD_EW:
    strlcpy(ascii_buffer, "\ty-\tn", sizeof(ascii_buffer));
    break;
  case SECT_D_ROAD_INT:
    strlcpy(ascii_buffer, "\ty+\tn", sizeof(ascii_buffer));
    break;
  case SECT_CAVE:
    strlcpy(ascii_buffer, "\tDC\tn", sizeof(ascii_buffer));
    break;
  case SECT_JUNGLE:
    strlcpy(ascii_buffer, "\tg&\tn", sizeof(ascii_buffer));
    break;
  case SECT_TUNDRA:
    strlcpy(ascii_buffer, "\tW.\tn", sizeof(ascii_buffer));
    break;
  case SECT_TAIGA:
    strlcpy(ascii_buffer, "\tgA\tn", sizeof(ascii_buffer));
    break;
  case SECT_BEACH:
    strlcpy(ascii_buffer, "\ty:\tn", sizeof(ascii_buffer));
    break;
  case SECT_SEAPORT:
    strlcpy(ascii_buffer, "\tRS\tn", sizeof(ascii_buffer));
    break;
  case SECT_INSIDE_ROOM:
    strlcpy(ascii_buffer, "\ty*\tn", sizeof(ascii_buffer));
    break;
  case SECT_RIVER:
    strlcpy(ascii_buffer, "\tB~\tn", sizeof(ascii_buffer));
    break;
  default:
    strlcpy(ascii_buffer, "\tr?\tn", sizeof(ascii_buffer));
    break;
  }

  return ascii_buffer;
}

static void append_wilderness_map_fragment(char **buffer_ptr, size_t *remaining,
                                           const char *fragment)
{
  int written;

  if (!buffer_ptr || !remaining || !fragment || *remaining <= 1)
    return;

  written = snprintf(*buffer_ptr, *remaining, "%s", fragment);
  if (written < 0)
  {
    **buffer_ptr = '\0';
    *remaining = 1;
    return;
  }

  if ((size_t)written >= *remaining)
  {
    *buffer_ptr += *remaining - 1;
    *remaining = 1;
    return;
  }

  *buffer_ptr += written;
  *remaining -= written;
}

static void append_wilderness_grid_border(char **buffer_ptr, size_t *remaining, int size)
{
  int x;

  append_wilderness_map_fragment(buffer_ptr, remaining, "+");
  for (x = 0; x < size; x++)
  {
    append_wilderness_map_fragment(buffer_ptr, remaining, "-+");
  }
  append_wilderness_map_fragment(buffer_ptr, remaining, "\r\n");
}

static const char *get_wilderness_grid_symbol(const struct wild_map_tile *tile)
{
  if (!tile || tile->vis == 0)
    return " ";

  switch (tile->sector_type)
  {
  case SECT_INSIDE:
    return "\tn\t[U9632/.]\tn";
  case SECT_CITY:
    return "\tw\t[U8962/C]\tn";
  case SECT_FIELD:
    return "\tg\t[U183/.]\tn";
  case SECT_FOREST:
    return "\tG\t[U9827/Y]\tn";
  case SECT_HILLS:
    return "\ty\t[U8745/n]\tn";
  case SECT_MOUNTAIN:
    return "\tw\t[U9650/^]\tn";
  case SECT_WATER_SWIM:
  case SECT_RIVER:
    return "\tB\t[U8776/~]\tn";
  case SECT_WATER_NOSWIM:
  case SECT_OCEAN:
    return "\tb\t[U8779/=]\tn";
  case SECT_FLYING:
    return "\tC\t[U9651/^]\tn";
  case SECT_UNDERWATER:
    return "\tb\t[U9673/U]\tn";
  case SECT_ZONE_START:
    return "\tR\t[U10022/X]\tn";
  case SECT_ROAD_NS:
    return "\tD\t[U9474/|]\tn";
  case SECT_ROAD_EW:
    return "\tD\t[U9472/-]\tn";
  case SECT_ROAD_INT:
    return "\tD\t[U9532/+]\tn";
  case SECT_DESERT:
    return "\tY\t[U9617/.]\tn";
  case SECT_MARSHLAND:
    return "\tM\t[U8769/,]\tn";
  case SECT_HIGH_MOUNTAIN:
    return "\tW\t[U916/^]\tn";
  case SECT_PLANES:
    return "\tM\t[U8226/.]\tn";
  case SECT_UD_WILD:
    return "\tM\t[U9831/Y]\tn";
  case SECT_UD_CITY:
    return "\tm\t[U8962/C]\tn";
  case SECT_UD_INSIDE:
    return "\tm\t[U9632/.]\tn";
  case SECT_UD_WATER:
    return "\tm\t[U8776/~]\tn";
  case SECT_UD_NOSWIM:
    return "\tM\t[U8779/=]\tn";
  case SECT_UD_NOGROUND:
    return "\tm\t[U9651/^]\tn";
  case SECT_LAVA:
    return "\tR\t[U8251/*]\tn";
  case SECT_D_ROAD_NS:
    return "\ty\t[U9474/|]\tn";
  case SECT_D_ROAD_EW:
    return "\ty\t[U9472/-]\tn";
  case SECT_D_ROAD_INT:
    return "\ty\t[U9532/+]\tn";
  case SECT_CAVE:
    return "\tD\t[U9670/C]\tn";
  case SECT_JUNGLE:
    return "\tg\t[U9824/&]\tn";
  case SECT_TUNDRA:
    return "\tW\t[U10052/*]\tn";
  case SECT_TAIGA:
    return "\tg\t[U9828/A]\tn";
  case SECT_BEACH:
    return "\ty\t[U9676/:]\tn";
  case SECT_SEAPORT:
    return "\tR\t[U9875/S]\tn";
  case SECT_INSIDE_ROOM:
    return "\ty\t[U10038/*]\tn";
  default:
    return "\tr\t[U63/?]\tn";
  }
}

static char *wilderness_grid_map_to_string(struct wild_map_tile **map, int size, int map_type)
{
  static char strmap[WILDERNESS_MAP_BUFFER_SIZE];
  char *mp = strmap;
  size_t remaining = sizeof(strmap);
  int x;
  int y;
  int centerx = ((size - 1) / 2);
  int centery = ((size - 1) / 2);

  (void)map_type;

  append_wilderness_grid_border(&mp, &remaining, size);

  for (y = size - 1; y >= 0; y--)
  {
    append_wilderness_map_fragment(&mp, &remaining, "|");
    for (x = 0; x < size; x++)
    {
      if ((x == centerx) && (y == centery))
        append_wilderness_map_fragment(&mp, &remaining, "\tM\t[U9678/*]\tn");
      else
        append_wilderness_map_fragment(&mp, &remaining, get_wilderness_grid_symbol(&map[x][y]));

      append_wilderness_map_fragment(&mp, &remaining, "|");
    }
    append_wilderness_map_fragment(&mp, &remaining, "\r\n");
    append_wilderness_grid_border(&mp, &remaining, size);
  }

  return strmap;
}

static char *wilderness_map_to_string(struct wild_map_tile **map, int size, int shape, int map_type)
{
  static char strmap[WILDERNESS_MAP_BUFFER_SIZE];
  char *mp = strmap;
  size_t remaining = sizeof(strmap);
  int x, y, i;
  bool region_colored = FALSE;
  int centerx = ((size - 1) / 2);
  int centery = ((size - 1) / 2);

  int weather_value = 0;

  strmap[0] = '\0';
  if (!map || size <= 0)
    return strmap;

  for (y = size - 1; y >= 0; y--)
  {
    for (x = 0; x < size; x++)
    {
      if (((shape == WILD_MAP_SHAPE_CIRCLE) &&
           (sqrt((centerx - x) * (centerx - x) + (centery - y) * (centery - y)) <=
            (centerx + 1))) ||
          (shape == WILD_MAP_SHAPE_RECT))
      {
        if ((x == centerx) && (y == centery))
        {
          /* Force ASCII-only for player marker to maintain alignment */
          append_wilderness_map_fragment(&mp, &remaining, "\tM*\tn");
        }
        else
        {
          /* Here we have to check the flag on the player, if they are viewing regions (only for STAFF) then the regions will show up
           * in different colors on the map using background colors. */
          for (i = 0; i < map[x][y].num_regions; i++)
          {
            if (FALSE && region_table[map[x][y].regions[i]].region_type == 1)
            {
              /* Geographic region */
              /* Pick a color */
              append_wilderness_map_fragment(&mp, &remaining, "\033[1;46m");
              region_colored = TRUE;
              break;
            }
          }
          if ((map_type == MAP_TYPE_NORMAL) ||
              (map_type == MAP_TYPE_WEATHER && map[x][y].weather < 178))
          {
            /* Force ASCII-only for wilderness maps to guarantee alignment */
            const char *symbol_to_use;
            if (map[x][y].vis == 0)
            {
              symbol_to_use = " ";
            }
            else if (map[x][y].glyph != NULL)
            {
              symbol_to_use = map[x][y].glyph;
            }
            else
            {
              /* Get ASCII-only symbol to avoid UTF-8 alignment issues */
              symbol_to_use = get_ascii_wilderness_symbol(map[x][y].sector_type);
            }
            append_wilderness_map_fragment(&mp, &remaining, symbol_to_use);
          }

          /* Check the map_type - if this is a weather map then overlay weather glyphs on the map */
          if (map_type == MAP_TYPE_WEATHER)
          {
            weather_value = map[x][y].weather;
            if (weather_value >= 225)
            {
              append_wilderness_map_fragment(&mp, &remaining, "\tYL\tn");
            }
            else if (weather_value >= 200)
            {
              append_wilderness_map_fragment(&mp, &remaining, "\tBR\tn");
            }
            else if (weather_value >= 178)
            {
              append_wilderness_map_fragment(&mp, &remaining, "\tbR\tn");
            }
          }

          if (region_colored == TRUE)
          {
            /* Set the background color back */
            append_wilderness_map_fragment(&mp, &remaining, "\033[1;40m");
            region_colored = FALSE;
          }
        }
      }
      else
      {
        append_wilderness_map_fragment(&mp, &remaining, " ");
      }
    }
    append_wilderness_map_fragment(&mp, &remaining, "\r\n");
  }

  return strmap;
}

#if defined(LUMINARI_CUTEST)
const char *wilderness_test_map_to_string(struct wild_map_tile **map, int size)
{
  return wilderness_map_to_string(map, size, WILD_MAP_SHAPE_RECT, MAP_TYPE_NORMAL);
}
#endif

/* Print a map with size 'size', centered on (x,y) */
void show_wilderness_map(struct char_data *ch, int size, int x, int y)
{
  struct wild_map_tile **map;
  struct wild_map_tile *data;
  size_t tile_count;
  int i;
  //int j;
  char *generated_desc = NULL;

  int xsize = size;
  int ysize = size;
  int centerx = ((xsize - 1) / 2);
  int centery = ((ysize - 1) / 2);

  if (!ch || xsize <= 0 || ysize <= 0 || (size_t)xsize > SIZE_MAX / (size_t)ysize)
    return;

  tile_count = (size_t)xsize * (size_t)ysize;
  if (tile_count > SIZE_MAX / sizeof(*data) || (size_t)xsize > SIZE_MAX / sizeof(*map))
    return;

  data = malloc(sizeof(*data) * tile_count);
  map = (struct wild_map_tile **)malloc(sizeof(struct wild_map_tile *) * xsize);
  if (!data || !map)
  {
    log("SYSERR: Unable to allocate a %dx%d wilderness map", xsize, ysize);
    free(data);
    free((void *)map);
    send_to_char(ch, "The wilderness map is temporarily unavailable.\r\n");
    return;
  }

  for (i = 0; i < xsize; i++)
  {
    map[i] = data + ((ptrdiff_t)i * ysize);
  }

  get_map(xsize, ysize, x, y, map);

  for (i = 0; i < xsize; i++)
  {
    line_vis(map, centerx, centery, i, 0);
    line_vis(map, centerx, centery, i, ysize - 1);
  }
  for (i = 0; i < ysize; i++)
  {
    line_vis(map, centerx, centery, 0, i);
    line_vis(map, centerx, centery, xsize - 1, i);
  }

  //  send_to_char(ch, "%s", wilderness_map_to_string(map, size));

  if (!IS_NPC(ch))
    if (IS_SET_AR(ROOM_FLAGS(IN_ROOM(ch)), ROOM_GENDESC) || IS_DYNAMIC(IN_ROOM(ch)))
    {
      generated_desc = gen_room_description(ch, IN_ROOM(ch));
      if (!IS_NPC(ch) && PRF_FLAGGED(ch, PRF_GUI_MODE))
      {
        // Display the map inline, with tags.
        send_to_char(ch,
                     "<WILDERNESS_MAP>\n"
                     "%s"
                     "</WILDERNESS_MAP>\n"
                     "\tn%s\tn\n",
                     wilderness_map_to_string(map, size, WILD_MAP_SHAPE_CIRCLE, MAP_TYPE_NORMAL),
                     generated_desc);
      }
      else
      {
        send_to_char(
            ch, "%s",
            strpaste(wilderness_map_to_string(map, size, WILD_MAP_SHAPE_CIRCLE, MAP_TYPE_NORMAL),
                     strfrmt(generated_desc, GET_SCREEN_WIDTH(ch) - size, size, FALSE, TRUE, TRUE),
                     " \tn"));
      }
      free(generated_desc);
    }
    else
    {
      if (!IS_NPC(ch) && PRF_FLAGGED(ch, PRF_GUI_MODE))
      {
        // Display the map inline, with tags.
        send_to_char(ch,
                     "<WILDERNESS_MAP>\n"
                     "%s"
                     "</WILDERNESS_MAP>\n"
                     "\tn%s\tn\n",
                     wilderness_map_to_string(map, size, WILD_MAP_SHAPE_CIRCLE, MAP_TYPE_NORMAL),
                     world[IN_ROOM(ch)].description);
      }
      else
      {
        send_to_char(
            ch, "%s",
            strpaste(wilderness_map_to_string(map, size, WILD_MAP_SHAPE_CIRCLE, MAP_TYPE_NORMAL),
                     strfrmt(world[IN_ROOM(ch)].description, GET_SCREEN_WIDTH(ch) - size, size,
                             FALSE, TRUE, TRUE),
                     " \tn"));
      }
    }
  else
    send_to_char(
        ch, "%s",
        strpaste(wilderness_map_to_string(map, size, WILD_MAP_SHAPE_CIRCLE, MAP_TYPE_NORMAL),
                 strfrmt(world[IN_ROOM(ch)].description, 80 - size, size, FALSE, TRUE, TRUE),
                 " \tn"));

  send_to_char(ch,
               " Current Location  : (\tC%d\tn, \tC%d\tn)\r\n"
               " Weather           : %d\r\n",
               /*                   " Current Elevation : %.3d   "
              " Current Moisture  : %d\r\n"
              " Gradient          : %f   "
              " Current Temp.     : %d\r\n"
              " Current Sector    : %s\r\n",  */
               x, y, get_weather(x, y));
  /*                   get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y),
                     get_moisture(NOISE_MATERIAL_PLANE_MOISTURE, x, y),
                     get_radial_gradient(x, y),
                     get_temperature(NOISE_MATERIAL_PLANE_ELEV, x, y),
                     sector_types[world[IN_ROOM(ch)].sector_type]);
   */

  free(data);
  free((void *)map);
}

/*
 * MEMORY MANAGEMENT NOTE: Dynamic room cleanup event
 *
 * This function automatically clears ROOM_OCCUPIED flag from unused
 * dynamic wilderness rooms. When this flag is cleared, the room
 * becomes available for reuse by find_available_wilderness_room().
 *
 * IMPORTANT: This function does NOT free room->name or room->description
 * strings. Those remain as either static pointers or dynamic allocations
 * and will be safely managed by assign_wilderness_room() when the room
 * is reused. This prevents memory corruption during room recycling.
 */
MUD_EVENT_CALLBACK(event_check_occupied)
{
  struct mud_event_data *pMudEvent = NULL;
  struct room_data *room = NULL;
  room_vnum rvnum = NOWHERE;
  room_rnum rnum = NOWHERE;

  pMudEvent = (struct mud_event_data *)event_obj;

  if (!pMudEvent)
    return 0;

  if (!pMudEvent->iId)
    return 0;

  rvnum = *((room_vnum *)pMudEvent->pStruct);
  rnum = real_room(rvnum);

  if (rnum == NOWHERE)
    return 0;
  else
    room = &world[rnum];

  /* Check to see if the room is occupied.  Check the following:
   * - Characters (Players/Mobiles)
   * - Objects
   * - Room Effects
   */
  if ((room->room_affections == 0) && (room->contents == NULL) && (room->people == NULL) &&
      (room->events && room->events->iSize == 1))
  {
    REMOVE_BIT_AR(ROOM_FLAGS(rnum), ROOM_OCCUPIED);
    return 0; /* No need to continue checking! */
  }
  else
  {
    return (long)10 RL_SEC; /* Keep checking every 10 seconds. */
  }

  /* If we got here something went terribly wrong. */
  return 0;
}

char *gen_ascii_wilderness_map(int size, int x, int y, int map_type)
{
  struct wild_map_tile **map;
  int i;
  int j;

  int xsize = size;
  int ysize = size;
  //int centerx = ((xsize - 1) / 2);
  //int centery = ((ysize - 1) / 2);

  char *mapstring = NULL;

  struct wild_map_tile *data;

  if (size <= 0)
    return NULL;

  CREATE(data, struct wild_map_tile, (size_t)xsize * (size_t)ysize);
  CREATE(map, struct wild_map_tile *, (size_t)xsize);

  for (i = 0; i < xsize; i++)
  {
    /* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound) -- CREATE sized map for xsize rows */
    map[i] = data + ((ptrdiff_t)i * ysize);
  }

  get_map(xsize, ysize, x, y, map);

  for (i = 0; i < xsize; i++)
    for (j = 0; j < ysize; j++)
      map[i][j].vis = 10;

  mapstring = wilderness_grid_map_to_string(map, size, map_type);

  if (map[0])
    free(map[0]);
  free((void *)map);

  return mapstring;
}

void save_map_to_file(const char *fn, int xsize, int ysize)
{
  gdImagePtr im; //declaration of the image
  FILE *out;     //output file
  int gray[255];
  int i, x, y;
  int color_by_sector[NUM_ROOM_SECTORS];
  int sector_type;
  room_rnum *room;
  double loc[2], pos[2];
  void *set;

  im = gdImageCreate(xsize, ysize); //create an image

  /* gray scale color allocation */

  //#define SECT_PLANES          18  // non-prime (no effect yet)
  //#define SECT_UD_WILD         19  // the outdoors of the underdark
  //#define SECT_UD_CITY	    20  // city in the underdark
  //#define SECT_UD_INSIDE 	    21  // inside in the underdark
  //#define SECT_UD_WATER	    22  // water in the underdark
  //#define SECT_UD_NOSWIM	    23  // water, boat needed, in the underdark
  //#define SECT_UD_NOGROUND     24  // chasm in the underdark (Flying)

  color_by_sector[SECT_LAVA] = gdImageColorAllocate(im, 245, 57, 0);
  color_by_sector[SECT_UNDERWATER] = gdImageColorAllocate(im, 25, 250, 237);
  color_by_sector[SECT_FLYING] = gdImageColorAllocate(im, 168, 234, 247);
  color_by_sector[SECT_INSIDE] = gdImageColorAllocate(im, 161, 161, 161);
  color_by_sector[SECT_CITY] = gdImageColorAllocate(im, 0, 0, 0);
  color_by_sector[SECT_CAVE] = gdImageColorAllocate(im, 77, 77, 77);
  color_by_sector[SECT_ROAD_NS] = gdImageColorAllocate(im, 97, 87, 82);
  color_by_sector[SECT_ROAD_EW] = gdImageColorAllocate(im, 97, 87, 82);
  color_by_sector[SECT_ROAD_INT] = gdImageColorAllocate(im, 97, 87, 82);
  color_by_sector[SECT_D_ROAD_NS] = gdImageColorAllocate(im, 107, 83, 48);
  color_by_sector[SECT_D_ROAD_EW] = gdImageColorAllocate(im, 107, 83, 48);
  color_by_sector[SECT_D_ROAD_INT] = gdImageColorAllocate(im, 107, 83, 48);
  color_by_sector[SECT_WATER_SWIM] = gdImageColorAllocate(im, 0, 0, 255);
  color_by_sector[SECT_RIVER] = gdImageColorAllocate(im, 0, 0, 255);
  color_by_sector[SECT_OCEAN] = gdImageColorAllocate(im, 0, 0, 128);
  color_by_sector[SECT_WATER_NOSWIM] = gdImageColorAllocate(im, 0, 0, 128);
  color_by_sector[SECT_DESERT] = gdImageColorAllocate(im, 255, 236, 159);
  color_by_sector[SECT_FIELD] = gdImageColorAllocate(im, 0, 128, 0);
  color_by_sector[SECT_HILLS] = gdImageColorAllocate(im, 139, 69, 19);
  color_by_sector[SECT_FOREST] = gdImageColorAllocate(im, 0, 100, 0);
  color_by_sector[SECT_JUNGLE] = gdImageColorAllocate(im, 85, 107, 47);
  color_by_sector[SECT_BEACH] = gdImageColorAllocate(im, 215, 208, 19);
  color_by_sector[SECT_INSIDE_ROOM] = gdImageColorAllocate(im, 215, 208, 19);
  color_by_sector[SECT_TAIGA] = gdImageColorAllocate(im, 107, 142, 35);
  color_by_sector[SECT_MOUNTAIN] = gdImageColorAllocate(im, 176, 176, 176);
  color_by_sector[SECT_TUNDRA] = gdImageColorAllocate(im, 240, 248, 255);
  color_by_sector[SECT_ZONE_START] = gdImageColorAllocate(im, 128, 0, 0);
  color_by_sector[SECT_SEAPORT] = gdImageColorAllocate(im, 128, 0, 0);
  color_by_sector[SECT_MARSHLAND] = gdImageColorAllocate(im, 33, 146, 75);

  for (i = 0; i < 255; i++)
  {
    gray[i] = gdImageColorAllocate(im, i, i, i);
  }

  for (y = (-ysize / 2); y < ysize / 2; y++)
  {
    for (x = (-xsize / 2); x < xsize / 2; x++)
    {
      /* We need to check for prebuilt rooms at these coordinates, as well
       * as regions that might change the sector type.  */
      /* Start with the default - The value returned for the generated wilderness. */
      sector_type = get_sector_type(get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, -y),
                                    get_temperature(NOISE_MATERIAL_PLANE_ELEV, x, -y),
                                    get_moisture(NOISE_MATERIAL_PLANE_MOISTURE, x, -y));

      /* Map should reflect changes from regions */
      struct region_list *regions_value = NULL;
      struct region_list *curr_region = NULL;
      struct path_list *paths = NULL;
      struct path_list *curr_path = NULL;

      /* Get the enclosing regions. */
      regions_value = get_enclosing_regions(real_zone(WILD_ZONE_VNUM), x, -y);
      /* Get the enclosing paths. */
      paths = get_enclosing_paths(real_zone(WILD_ZONE_VNUM), x, -y);

      /* Override default values with region-based values. */
      for (curr_region = regions_value; curr_region != NULL; curr_region = curr_region->next)
      {
        /* Check if region_table is valid and rnum is within bounds */
        if (!region_table || curr_region->rnum > top_of_region_table)
        {
          log("SYSERR: Invalid region rnum %" PRI_IDX " in wilderness function", curr_region->rnum);
          continue;
        }

        switch (region_table[curr_region->rnum].region_type)
        {
        case REGION_SECTOR:
          sector_type = region_table[curr_region->rnum].region_props;

          break;
        case REGION_SECTOR_TRANSFORM:
        case REGION_GEOGRAPHIC:
        case REGION_ENCOUNTER:
        default:
          break;
        }
      }

      /* Override default values with path-based values. */
      for (curr_path = paths; curr_path != NULL; curr_path = curr_path->next)
      {
        switch (path_table[curr_path->rnum].path_type)
        {
        case PATH_ROAD:
        case PATH_RIVER:
          sector_type = path_table[curr_path->rnum].path_props;
          break;
        default:
          break;
        }
      }

      /* use the kd_wilderness_rooms kd-tree index to look up the nearby rooms */
      loc[0] = x;
      loc[1] = -y;
      set = kd_nearest_range(kd_wilderness_rooms, loc, 1); /* size is 1, we check each coord. */

      while (!kd_res_end(set))
      {
        room = (room_rnum *)kd_res_item(set, pos);
        sector_type = world[*room].sector_type;

        /* go to the next entry */
        kd_res_next(set);
      }

      kd_res_free(set);

      /* Use greytones for impassable mountains. */
      if (sector_type == SECT_HIGH_MOUNTAIN)
        gdImageSetPixel(im, x + xsize / 2, ysize / 2 + y,
                        gray[get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, -y)]);
      else
        gdImageSetPixel(im, x + xsize / 2, ysize / 2 + y, color_by_sector[sector_type]);

      /* Free the region and path lists after use */
      free_region_list(regions_value);
      free_path_list(paths);
    }
  }

  out = fopen_restricted(fn, "wb");
  if (out == NULL)
  {
    log("SYSERR: Unable to open %s for writing: %s", fn, strerror(errno));
    gdImageDestroy(im);
    return;
  }
  gdImagePng(im, out);
  fclose(out);
  gdImageDestroy(im);
}

void save_noise_to_file(int idx, const char *fn, int xsize, int ysize, int zoom)
{
  gdImagePtr im; //declaration of the image
  FILE *out;     //output file
  int gray[255];
  int i, x, y;
  double pixel;
  //  double dist;
  double trans_x, trans_y;

  //  int canvas_x = (zoom == 0 ? xsize : xsize/(2*zoom));
  //  int canvas_y = (zoom == 0 ? ysize : ysize/(2*zoom));
  int canvas_x = xsize;
  int canvas_y = ysize;

  im = gdImageCreate(canvas_x, canvas_y); //create an image

  /* color allocation for gray scale */

  for (i = 0; i < 255; i++)
  {
    gray[i] = gdImageColorAllocate(im, i, i, i);
  }

  for (y = 0; y <= canvas_x; y++)
  {
    for (x = 0; x <= canvas_y; x++)
    {
      trans_x = x / (double)((xsize / 4.0) * (zoom == 0 ? 1 : 0.5 * zoom));
      trans_y = y / (double)((ysize / 4.0) * (zoom == 0 ? 1 : 0.5 * zoom));

      pixel = PerlinNoise2D(idx, trans_x, trans_y, 2.0, 2.0, 16);

      pixel = (pixel + 1) / 2.0;
      //      pixel =1.0 -  (pixel < 0 ? -pixel : pixel);
      //      pixel *= pixel;

      //      dist = PerlinNoise2D(idx+1, trans_x, trans_y, 2.0, 2.0, 16);

      //      pixel = pixel + 2.0*dist;

      //      pixel = (pixel + 1.6)/4.0;

      gdImageSetPixel(im, x, y, gray[(int)(255 * pixel)]);
    }
  }

  out = fopen_restricted(fn, "wb");
  if (out == NULL)
  {
    log("SYSERR: Unable to open %s for writing: %s", fn, strerror(errno));
    gdImageDestroy(im);
    return;
  }
  gdImagePng(im, out);
  fclose(out);
  gdImageDestroy(im);
}

void generate_river(struct char_data *ch, int dir, region_vnum vnum, const char *name)
{
  /* Start at your current wilderness location, then create a river that meanders in direction 'dir' */
  int x, y, vtx, i;
  /* int elevation; */
  struct vertex vertices[1024];
  int num_vertices = 0;
  int sector_type;
  room_rnum *room;
  double loc[2], pos[2];
  void *set;
  int move_dir = dir;
  int new_move_dir = -1;

  /* Path structure. */
  struct path_data river;

  if (IN_ROOM(ch) != NOWHERE && !IS_WILDERNESS_VNUM(world[IN_ROOM(ch)].number))
  {
    send_to_char(ch, "This command is only valid in the wilderness.");
    return;
  }

  /* Now we are sure we are in the wilderness.  Get our coords. */
  x = world[IN_ROOM(ch)].coords[X_COORD];
  y = world[IN_ROOM(ch)].coords[Y_COORD];

  num_vertices = 0;
  vtx = 0;

  sector_type = world[IN_ROOM(ch)].sector_type;

  while ((sector_type != SECT_WATER_SWIM) && (sector_type != SECT_WATER_NOSWIM) &&
         (sector_type != SECT_OCEAN))
  {
    /* dummy check */
    if (num_vertices == 1024)
    {
      break;
    }

    //CREATE(vertices, struct vertex, 1);

    vertices[vtx].x = x;
    vertices[vtx].y = y;

    num_vertices++;
    vtx++;

    /* Find the next room, using gradient descent: */
    int new_x = x;
    int new_y = y;
    int elev = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y);
    int n_elev = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y + 1);
    int e_elev = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x + 1, y);
    int s_elev = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y - 1);
    int w_elev = get_elevation(NOISE_MATERIAL_PLANE_ELEV, x - 1, y);

    if (move_dir != SOUTH && n_elev < elev)
    {
      new_move_dir = NORTH;
      elev = n_elev;
      new_x = x;
      new_y = y + 1;
    }
    if (move_dir != WEST && e_elev < elev)
    {
      new_move_dir = EAST;
      elev = e_elev;
      new_x = x + 1;
      new_y = y;
    }
    if (move_dir != NORTH && s_elev < elev)
    {
      new_move_dir = SOUTH;
      elev = s_elev;
      new_x = x;
      new_y = y - 1;
    }
    if (move_dir != EAST && w_elev < elev)
    {
      new_move_dir = WEST;
      new_x = x - 1;
      new_y = y;
    }

    /* Check if we have visited this location before */
    for (i = 0; i < num_vertices; i++)
    {
      if ((x == new_x && y == new_y) || (vertices[i].x == new_x && vertices[i].y == new_y))
      {
        if (new_move_dir != NORTH)
        {
          new_move_dir = NORTH;
          new_x = x;
          new_y = y + 1;
        }
        if (new_move_dir != EAST)
        {
          new_move_dir = EAST;
          new_x = x + 1;
          new_y = y;
        }
        if (new_move_dir != SOUTH)
        {
          new_move_dir = SOUTH;
          new_x = x;
          new_y = y - 1;
        }
        if (new_move_dir != WEST)
        {
          new_move_dir = WEST;
          new_x = x - 1;
          new_y = y;
        }
      }
    }

    move_dir = new_move_dir;
    x = new_x;
    y = new_y;

    /* We need to check for prebuilt rooms at these coordinates, as well
     * as regions that might change the sector type.  */
    /* Start with the default - The value returned for the generated wilderness. */
    sector_type = get_sector_type(get_elevation(NOISE_MATERIAL_PLANE_ELEV, x, y),
                                  get_temperature(NOISE_MATERIAL_PLANE_ELEV, x, y),
                                  get_moisture(NOISE_MATERIAL_PLANE_MOISTURE, x, y));

    /* Should reflect changes from regions */
    struct region_list *regions_value = NULL;
    struct region_list *curr_region = NULL;
    struct path_list *paths = NULL;
    struct path_list *curr_path = NULL;

    /* Get the enclosing regions. */
    regions_value = get_enclosing_regions(real_zone(WILD_ZONE_VNUM), x, y);
    /* Get the enclosing paths. */
    paths = get_enclosing_paths(real_zone(WILD_ZONE_VNUM), x, y);

    /* Override default values with region-based values. */
    for (curr_region = regions_value; curr_region != NULL; curr_region = curr_region->next)
    {
      switch (region_table[curr_region->rnum].region_type)
      {
      case REGION_SECTOR:
        sector_type = region_table[curr_region->rnum].region_props;

        break;
      case REGION_SECTOR_TRANSFORM:
      case REGION_GEOGRAPHIC:
      case REGION_ENCOUNTER:
      default:
        break;
      }
    }

    /* Override default values with path-based values. */
    for (curr_path = paths; curr_path != NULL; curr_path = curr_path->next)
    {
      switch (path_table[curr_path->rnum].path_type)
      {
      case PATH_ROAD:
      case PATH_RIVER:
        sector_type = path_table[curr_path->rnum].path_props;
        break;
      default:
        break;
      }
    }

    /* use the kd_wilderness_rooms kd-tree index to look up the nearby rooms */
    loc[0] = x;
    loc[1] = -y;
    set = kd_nearest_range(kd_wilderness_rooms, loc, 1); /* size is 1, we check each coord. */

    while (!kd_res_end(set))
    {
      room = (room_rnum *)kd_res_item(set, pos);
      sector_type = world[*room].sector_type;

      /* go to the next entry */
      kd_res_next(set);
    }
    kd_res_free(set);

    /* Free the region and path lists after use */
    free_region_list(regions_value);
    free_path_list(paths);
  }

  /* Create the structure for the path */
  river.vnum = vnum;
  river.zone = world[IN_ROOM(ch)].zone;
  river.name = STRALLOC(name);
  river.path_type = 5; /* Corresponds to river glyphs in the db */
  river.path_props = PATH_STREAM;
  river.num_vertices = num_vertices;
  if (num_vertices == 0)
  {
    free(river.name);
    send_to_char(ch, "A river cannot start in water.\r\n");
    return;
  }

  CREATE(river.vertices, struct vertex, num_vertices);

  for (vtx = 0; vtx < num_vertices; vtx++)
  {
    river.vertices[vtx].x = vertices[vtx].x;
    river.vertices[vtx].y = vertices[vtx].y;
  }

  insert_path(&river);

  /* Done with this. */
  free(river.name);
  free(river.vertices);

  /* Now display the vertices to the player */
  /*sprintf(buf, "River Path: ");
  for (vtx = 0; vtx < num_vertices; vtx++) {
    char buf2[100];
    sprintf(buf2, "%d %d,", vertices[vtx].x, vertices[vtx].y);
    strcat(buf, buf2);
  }
  send_to_char(ch, buf);
   */
}
