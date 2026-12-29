/* Copywright 2007 Stephen Squires */

#include "conf.h"
#include "core/sysdep.h"
#include "core/structs.h"
#include "core/utils.h"
#include "core/db.h"
#include "magic/spells.h"
#include "core/interpreter.h"
#include "core/constants.h"
#include "act/act.h"
#include "core/handler.h"
#include "core/comm.h"
#include "char_descs.h"
#include "character/race.h"
#include "dgscript/dg_scripts.h"
#include "character/class.h"
#include "comms/mail.h"
#include "roleplay.h"
#include "character/character_creation.h"
#include "net/onboarding.h"

/* External function declarations */

const char *const eye_descriptions[] = {"undefined",
                                        "blue",
                                        "green",
                                        "brown",
                                        "hazel",
                                        "aquamarine",
                                        "emerald",
                                        "sapphire",
                                        "chocolate",
                                        "honey-tinged",
                                        "wild-looking",
                                        "crazed",
                                        "gleaming",
                                        "glowing",
                                        "intelligent",
                                        "wise-looking",
                                        "shimmering",
                                        "stern",
                                        "calm-looking",
                                        "serene",
                                        "serious-looking",
                                        "sad",
                                        "cheerful",
                                        "intense",
                                        "fierce",
                                        "wild",
                                        "kind-looking",
                                        "lavender",
                                        "tired-looking",
                                        "bored-looking",
                                        "bright",
                                        "alert",
                                        "angry-looking",
                                        "mischevious",
                                        "glaring",
                                        "appraising",
                                        "mysterious",
                                        "emotionless",
                                        "blank",
                                        "disapproving",
                                        "caring",
                                        "compassionate",
                                        "fearful",
                                        "fearless",
                                        "searching",
                                        "blind",
                                        "\n"};

const char *const nose_descriptions[] = {"undefined",
                                         "a big",
                                         "a large",
                                         "a small",
                                         "a button",
                                         "a crooked",
                                         "a hooked",
                                         "a hawk-like",
                                         "a bulbous",
                                         "a thin",
                                         "a long",
                                         "a misshapen",
                                         "a broken",
                                         "a noble-looking",
                                         "a short and thin",
                                         "a short and wide",
                                         "a long and wide",
                                         "a long and thin",
                                         "a perfect-looking",
                                         "a rosy-red",
                                         "a runny",
                                         "a hairy",
                                         "a fair",
                                         "a pretty",
                                         "a handsome",
                                         "\n"};

const char *const ear_descriptions[] = {

    "undefined",
    "large",
    "big",
    "long",
    "small",
    "prominent",
    "misshapen",
    "pointed",
    "scarred",
    "tattooed",
    "pierced",
    "tattooed",
    "multiply pierced",
    "astute",
    "alert",
    "torn and tattered",
    "\n"};

const char *const face_descriptions[] = {

    "undefined", "handsome",  "pretty",   "ugly",       "attractive", "comely",      "unattractive",
    "scarred",   "monstrous", "fierce",   "mouse-like", "hawk-like",  "rat-like",    "horse-like",
    "bullish",   "fine",      "noble",    "chubby",     "fair",       "bull-like",   "pig-like",
    "masculine", "feminine",  "boyish",   "girlish",    "garish",     "frightening", "demon-like",
    "angellic",  "celestial", "infernal", "robotic",    "\n"};

const char *const scar_descriptions[] = {

    "undefined",
    "a scar on the right cheek",
    "a scar on the left cheek",
    "a scar across the left eye",
    "a scar across the right eye",
    "a scar across the chin",
    "a scar across the nose",
    "a scar across the neck",
    "scars all over the face",
    "a scar on the left hand",
    "a scar on the right hand",
    "a scar on the left arm",
    "a scar on the right arm",
    "a scar across the chest",
    "a scar across the torso",
    "scars all over the body",
    "a scar on the back",
    "scars all over the back",
    "a scar on the left leg",
    "a scar on the right leg",
    "a scar on the left foot",
    "a scar on the right foot",
    "scars all over the legs",
    "\n"};

const char *const hair_descriptions[] = {

    "undefined",
    "short red hair",
    "long red hair",
    "cropped red hair",
    "a red pony-tail",
    "a red topknot",
    "a red crown of hair",
    "short auburn hair",
    "long auburn hair",
    "cropped auburn hair",
    "an auburn pony-tail",
    "an auburn topknot",
    "an auburn crown of hair",
    "short blonde hair",
    "long blonde hair",
    "cropped blonde hair",
    "a blonde pony-tail",
    "a blonde topknot",
    "a blonde crown of hair",
    "short sandy-blonde hair",
    "long sandy-blonde hair",
    "cropped sandy-blonde hair",
    "a sandy-blonde pony-tail",
    "a sandy-blonde topknot",
    "a sandy-blonde crown of hair",
    "short brown hair",
    "long brown hair",
    "cropped brown hair",
    "a brown pony-tail",
    "a brown topknot",
    "a brown crown of hair",
    "short black hair",
    "long black hair",
    "cropped black hair",
    "a black pony-tail",
    "a black topknot",
    "a black crown of hair",
    "short white hair",
    "long white hair",
    "cropped white hair",
    "a white pony-tail",
    "a white topknot",
    "a white crown of hair",
    "short silver hair",
    "long silver hair",
    "cropped silver hair",
    "a silver pony-tail",
    "a silver topknot",
    "a white crown of silver",
    "long dreadlocks",
    "long, braided hair",
    "braided corn-rows",
    "a shaven, tattooed scalp",
    "a bald, misshapen head",
    "a single, long braid",
    "a shaven head and braided topknot",
    "a bald head",
    "a cleanly-shaven head",
    "\n"};

const char *const build_descriptions[] = {

    "undefined",  "tall",     "short",          "stocky",   "average",  "huge",
    "monstrous",  "gigantic", "tiny",           "delicate", "frail",    "towering",
    "snake-like", "wiry",     "bulging",        "obese",    "chubby",   "muscular",
    "thin",       "athletic", "barrel-chested", "sinewy",   "sculpted", "solid",
    "normal",     "lithe",    "curvy",          "hulking",  "\n"};

const char *const complexion_descriptions[] = {

    "undefined", "white", "pale",      "dark",  "tanned", "bronzed",   "freckled", "weathered",
    "brown",     "black", "chocolate", "olive", "fair",   "jet black", "\n"};

const char *const fur_descriptions[] = {"undefined",
                                        "white fur",
                                        "brown fur",
                                        "black fur",
                                        "reddish fur",
                                        "grey fur",
                                        "white and brown fur",
                                        "white and black fur",
                                        "white and red fur",
                                        "white and grey fur",
                                        "brown and black fur",
                                        "brown and red fur",
                                        "brown and grey fur",
                                        "black and red fur",
                                        "black and grey fur",
                                        "red and grey fur",
                                        "\n"};

const char *const skin_descriptions[] = {
    "undefined",   "white skin",  "brown skin", "dark brown skin", "light brown skin",
    "black skin",  "green skin",  "blue skin",  "red skin",        "orange skin",
    "purple skin", "yellow skin", "\n"};

const char *const scales_descriptions[] = {
    "undefined",         "white scales",       "brown scales",
    "dark brown scales", "light brown scales", "black scales",
    "green scales",      "blue scales",        "red scales",
    "orange scales",     "purple scales",      "yellow scales",
    "gold scales",       "silver scales",      "brass scales",
    "bronze scales",     "copper scales",      "\n"};

const char *horn_descriptions[] = {"a pair of short horns",  "a pair of long horns",
                                   "a pair of curved horns", "multiple short horns",
                                   "a crown of short horns", "a ridge of short horns",
                                   "ridges of short horns",  "\n"};

struct short_desc_feature_info
{
  const char *id;
  const char *label;
};

static const struct short_desc_feature_info short_desc_features[NUM_FEATURE_TYPES + 1] = {
    [FEATURE_TYPE_UNDEFINED] = {"undefined", "Undefined"},
    [FEATURE_TYPE_EYES] = {"eyes", "Eyes"},
    [FEATURE_TYPE_NOSE] = {"nose", "Nose"},
    [FEATURE_TYPE_EARS] = {"ears", "Ears"},
    [FEATURE_TYPE_FACE] = {"face", "Face"},
    [FEATURE_TYPE_SCAR] = {"scars", "Scars"},
    [FEATURE_TYPE_HAIR] = {"hair", "Hair"},
    [FEATURE_TYPE_BUILD] = {"build", "Build"},
    [FEATURE_TYPE_COMPLEXION] = {"complexion", "Complexion"},
    [FEATURE_TYPE_FUR] = {"fur", "Fur"},
    [FEATURE_TYPE_SKIN] = {"skin", "Skin color"},
    [FEATURE_TYPE_HORNS] = {"horns", "Horns"},
    [FEATURE_TYPE_SCALES] = {"scales", "Scales"},
};

const char *short_desc_feature_id(int feature)
{
  if (feature < 1 || feature > NUM_FEATURE_TYPES)
    return "unknown";

  return short_desc_features[feature].id;
}

const char *short_desc_feature_label(int feature)
{
  if (feature < 1 || feature > NUM_FEATURE_TYPES)
    return "Unknown";

  return short_desc_features[feature].label;
}

bool short_desc_feature_allowed(struct char_data *ch, int feature)
{
  if (ch == NULL || feature < 1 || feature > NUM_FEATURE_TYPES)
    return FALSE;

  if (feature == FEATURE_TYPE_FUR && !is_furry(GET_REAL_RACE(ch)))
    return FALSE;
  if (feature == FEATURE_TYPE_HORNS && !has_horns(GET_REAL_RACE(ch)))
    return FALSE;
  if (feature == FEATURE_TYPE_HAIR && race_has_no_hair(GET_REAL_RACE(ch)))
    return FALSE;
  if (feature == FEATURE_TYPE_SCALES && !has_scales(GET_REAL_RACE(ch)))
    return FALSE;

  return TRUE;
}

int short_desc_adjective_count(int feature)
{
  switch (feature)
  {
  case FEATURE_TYPE_FUR:
    return NUM_FUR_DESCRIPTORS - 1;
  case FEATURE_TYPE_SKIN:
    return NUM_SKIN_DESCRIPTORS - 1;
  case FEATURE_TYPE_HORNS:
    return NUM_HORNS_DESCRIPTORS - 1;
  case FEATURE_TYPE_SCALES:
    return NUM_SCALES_DESCRIPTORS - 1;
  case FEATURE_TYPE_EYES:
    return NUM_EYE_DESCRIPTORS - 1;
  case FEATURE_TYPE_NOSE:
    return NUM_NOSE_DESCRIPTORS - 1;
  case FEATURE_TYPE_EARS:
    return NUM_EAR_DESCRIPTORS - 1;
  case FEATURE_TYPE_FACE:
    return NUM_FACE_DESCRIPTORS - 1;
  case FEATURE_TYPE_SCAR:
    return NUM_SCAR_DESCRIPTORS - 1;
  case FEATURE_TYPE_HAIR:
    return NUM_HAIR_DESCRIPTORS - 1;
  case FEATURE_TYPE_BUILD:
    return NUM_BUILD_DESCRIPTORS - 1;
  case FEATURE_TYPE_COMPLEXION:
    return NUM_COMPLEXION_DESCRIPTORS - 1;
  default:
    return 0;
  }
}

const char *short_desc_adjective_label(int feature, int adjective)
{
  if (adjective < 1 || adjective > short_desc_adjective_count(feature))
    return NULL;

  switch (feature)
  {
  case FEATURE_TYPE_FUR:
    return fur_descriptions[adjective];
  case FEATURE_TYPE_SKIN:
    return skin_descriptions[adjective];
  case FEATURE_TYPE_HORNS:
    return horn_descriptions[adjective];
  case FEATURE_TYPE_SCALES:
    return scales_descriptions[adjective];
  case FEATURE_TYPE_EYES:
    return eye_descriptions[adjective];
  case FEATURE_TYPE_NOSE:
    return nose_descriptions[adjective];
  case FEATURE_TYPE_EARS:
    return ear_descriptions[adjective];
  case FEATURE_TYPE_FACE:
    return face_descriptions[adjective];
  case FEATURE_TYPE_SCAR:
    return scar_descriptions[adjective];
  case FEATURE_TYPE_HAIR:
    return hair_descriptions[adjective];
  case FEATURE_TYPE_BUILD:
    return build_descriptions[adjective];
  case FEATURE_TYPE_COMPLEXION:
    return complexion_descriptions[adjective];
  default:
    return NULL;
  }
}

char *current_short_desc_for_values(struct char_data *ch, int descriptor_1, int adjective_1,
                                    int descriptor_2, int adjective_2)
{
  int i = 0;
  char desc[MEDIUM_STRING];
  char adj1[SMALL_STRING];
  char adj2[SMALL_STRING];
  char final[MEDIUM_STRING * 2]; /* Increased to handle desc + adj1 + adj2 */

  int race = GET_RACE(ch);
  int sex = GET_SEX(ch);
  int pcd1 = descriptor_1;
  int pca1 = adjective_1;
  int pcd2 = descriptor_2;
  int pca2 = adjective_2;

  /*
        if (AFF_FLAGGED(ch, AFF_DISGUISED) && !DISGUISE_SEEN(ch))
        {
            race = GET_DISGUISE_RACE(ch);
            sex = GET_DISGUISE_SEX(ch);
            pcd1 = GET_DISGUISE_DESC_1(ch);
            pca1 = GET_DISGUISE_ADJ_1(ch);
            pcd2 = GET_DISGUISE_DESC_2(ch);
            pca2 = GET_DISGUISE_ADJ_2(ch);
        }
    */

  snprintf(desc, sizeof(desc), "%s %s %s %s", AN(character_ages[GET_CH_AGE(ch)]),
           character_ages[GET_CH_AGE(ch)], genders[(int)sex], race_list[(int)race].name);
  snprintf(adj1, sizeof(adj1), "\tn");
  snprintf(adj2, sizeof(adj2), "\tn");

  switch (pcd1)
  {
  case FEATURE_TYPE_FUR:
    snprintf(adj1, sizeof(adj1), " with %s", fur_descriptions[pca1]);
    break;

  case FEATURE_TYPE_SKIN:
    snprintf(adj1, sizeof(adj1), " with %s", skin_descriptions[pca1]);
    break;

  case FEATURE_TYPE_SCALES:
    snprintf(adj1, sizeof(adj1), " with %s", scales_descriptions[pca1]);
    break;

  case FEATURE_TYPE_HORNS:
    snprintf(adj1, sizeof(adj1), " with %s", horn_descriptions[pca1]);
    break;

  case FEATURE_TYPE_EYES:
    snprintf(adj1, sizeof(adj1), " with %s eyes", eye_descriptions[pca1]);
    break;

  case FEATURE_TYPE_NOSE:
    snprintf(adj1, sizeof(adj1), " with %s nose", nose_descriptions[pca1]);
    break;

  case FEATURE_TYPE_EARS:
    snprintf(adj1, sizeof(adj1), " with %s ears", ear_descriptions[pca1]);
    break;

  case FEATURE_TYPE_FACE:
    snprintf(adj1, sizeof(adj1), " with %s features", face_descriptions[pca1]);
    break;

  case FEATURE_TYPE_SCAR:
    snprintf(adj1, sizeof(adj1), " with %s", scar_descriptions[pca1]);
    break;

  case FEATURE_TYPE_HAIR:
    snprintf(adj1, sizeof(adj1), " with %s", hair_descriptions[pca1]);
    break;

  case FEATURE_TYPE_BUILD:
    snprintf(adj1, sizeof(adj1), " with %s %s frame", AN(build_descriptions[pca1]),
             build_descriptions[pca1]);
    break;

  case FEATURE_TYPE_COMPLEXION:
    snprintf(adj1, sizeof(adj1), " with %s %s %s", AN(complexion_descriptions[pca1]),
             complexion_descriptions[pca1], "complexion");
    break;
  default:
    break;
  }

  switch (pcd2)
  {
  case FEATURE_TYPE_FUR:
    snprintf(adj2, sizeof(adj2), " with %s", fur_descriptions[pca2]);
    break;

  case FEATURE_TYPE_SKIN:
    snprintf(adj2, sizeof(adj2), " with %s", skin_descriptions[pca2]);
    break;

  case FEATURE_TYPE_HORNS:
    snprintf(adj2, sizeof(adj2), " with %s", horn_descriptions[pca2]);
    break;

  case FEATURE_TYPE_SCALES:
    snprintf(adj2, sizeof(adj2), " with %s", scales_descriptions[pca2]);
    break;

  case FEATURE_TYPE_EYES:
    snprintf(adj2, sizeof(adj2), " and %s eyes", eye_descriptions[pca2]);
    break;

  case FEATURE_TYPE_NOSE:
    snprintf(adj2, sizeof(adj2), " and %s nose", nose_descriptions[pca2]);
    break;

  case FEATURE_TYPE_EARS:
    snprintf(adj2, sizeof(adj2), " and %s ears", ear_descriptions[pca2]);
    break;

  case FEATURE_TYPE_FACE:
    snprintf(adj2, sizeof(adj2), " and %s features", face_descriptions[pca2]);
    break;

  case FEATURE_TYPE_SCAR:
    snprintf(adj2, sizeof(adj2), " and %s", scar_descriptions[pca2]);
    break;

  case FEATURE_TYPE_HAIR:
    snprintf(adj2, sizeof(adj2), " and %s", hair_descriptions[pca2]);
    break;

  case FEATURE_TYPE_BUILD:
    snprintf(adj2, sizeof(adj2), " and %s %s frame", AN(build_descriptions[pca2]),
             build_descriptions[pca2]);
    break;

  case FEATURE_TYPE_COMPLEXION:
    snprintf(adj2, sizeof(adj2), " and %s %s complexion", AN(complexion_descriptions[pca2]),
             complexion_descriptions[pca2]);
    break;
  default:
    break;
  }

  /*
    if (DISGUISE_SEEN(ch) && GET_DISGUISE_ROLL(ch) > 0)
    {
        strcat(desc, " (disguised)");
    }
    */

  snprintf(final, sizeof(final), "%s%s%s", desc, adj1, adj2);

  for (i = 0; (size_t)i < strlen(final); i++)
    final[i] = (char)tolower((unsigned char) final[i]);

  return strdup(final);
}

char *current_short_desc(struct char_data *ch)
{
  return current_short_desc_for_values(ch, GET_PC_DESCRIPTOR_1(ch), GET_PC_ADJECTIVE_1(ch),
                                       GET_PC_DESCRIPTOR_2(ch), GET_PC_ADJECTIVE_2(ch));
}

char *current_morphed_desc(struct char_data *ch)
{
  static char desc[200];

  snprintf(desc, sizeof(desc), "%s (morphed)", current_short_desc(ch));

  return desc;
}

char *current_wildshape_desc(struct char_data *ch)
{
  static char desc[200];

  snprintf(desc, sizeof(desc), "%s (wildshaped)", current_short_desc(ch));

  return desc;
}

char *current_disguise_desc(struct char_data *ch)
{
  static char desc[200];

  snprintf(desc, sizeof(desc), "%s (disguised)", current_short_desc(ch));

  return desc;
}

static void short_desc_descriptors_menu(struct char_data *ch)
{
  SEND_TO_Q(
      "Please choose a descriptor from the list.  This will determine what kind of feature\r\n"
      "you wish to add to your short description.  Once chosen you will choose a specific\r\n"
      "describing adjective for the feature you chose.\r\n\r\n",
      ch->desc);

  SEND_TO_Q("1)  Describe Eyes\r\n"
            "2)  Describe Nose\r\n"
            "3)  Describe Ears\r\n"
            "4)  Describe Face\r\n"
            "5)  Describe Scars\r\n"
            "6)  Describe Hair\r\n"
            "7)  Describe Build\r\n"
            "8)  Describe Complexion\r\n"
            "9)  Describe Fur\r\n"
            "10) Describe Skin Color\r\n"
            "11) Describe Horns\r\n"
            "12) Describe Scales\r\n"
            "\r\n",
            ch->desc);
}

static void short_desc_adjectives_menu(struct char_data *ch, int which_desc)
{
  char buf[100];
  int i = 1;

  SEND_TO_Q("Please choose an adjective to describe the descriptor you just chose.\r\n\r\n",
            ch->desc);

  switch (which_desc)
  {
  case FEATURE_TYPE_FUR:
    while (i < NUM_FUR_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, fur_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_SKIN:
    while (i < NUM_SKIN_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, skin_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_HORNS:
    while (i < NUM_HORNS_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, horn_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_SCALES:
    while (i < NUM_SCALES_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, scales_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_EYES:
    while (i < NUM_EYE_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, eye_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_NOSE:
    while (i < NUM_NOSE_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, nose_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_EARS:
    while (i < NUM_EAR_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s n", i, ear_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_FACE:
    while (i < NUM_FACE_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, face_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_SCAR:
    while (i < NUM_SCAR_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, scar_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_HAIR:
    while (i < NUM_HAIR_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, hair_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_BUILD:
    while (i < NUM_BUILD_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, build_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;

  case FEATURE_TYPE_COMPLEXION:
    while (i < NUM_COMPLEXION_DESCRIPTORS)
    {
      snprintf(buf, sizeof(buf), "%d) %-30s ", i, complexion_descriptions[i]);

      if (i % 2 == 1)
        strlcat(buf, "\r\n", sizeof(buf));

      SEND_TO_Q(buf, ch->desc);
      i++;
    }
    break;
  default:
    break;
  }

  if (i % 2 == 0)
    SEND_TO_Q("\r\n", ch->desc);

  SEND_TO_Q("\r\n", ch->desc);
}

static int count_adjective_types(int which_desc)
{
  return short_desc_adjective_count(which_desc);
}

void HandleStateGenericsDescsIntro(struct descriptor_data *d, char *arg)
{
  int changeStateTo;
  char *tmpdesc = NULL;

  if (arg != NULL && !strcmp(arg, "0") && !d->forced_short_desc_setup)
  {
    roleplay_pending_clear(d);
    show_character_rp_menu(d);
    STATE(d) = CON_CHAR_RP_MENU;
    return;
  }

  if (!d->roleplay_pending.short_description_active)
  {
    d->roleplay_pending.short_description_active = TRUE;
    d->roleplay_pending.short_descriptor_1 = 0;
    d->roleplay_pending.short_adjective_1 = 0;
    d->roleplay_pending.short_descriptor_2 = 0;
    d->roleplay_pending.short_adjective_2 = 0;
  }

  SEND_TO_Q("Current short description: \tW", d);
  tmpdesc = current_short_desc_for_values(
      d->character, d->roleplay_pending.short_descriptor_1, d->roleplay_pending.short_adjective_1,
      d->roleplay_pending.short_descriptor_2, d->roleplay_pending.short_adjective_2);
  SEND_TO_Q(tmpdesc, d);
  free(tmpdesc);
  SEND_TO_Q("\tn\r\n\r\n", d);
  short_desc_descriptors_menu(d->character);
  changeStateTo = CON_GEN_DESCS_DESCRIPTORS_1;
  STATE(d) = changeStateTo;
}

void HandleStateGenericDescsDescriptors1(struct descriptor_data *d, char *arg)
{
  int changeStateTo;
  int type;

  if (d == NULL || arg == NULL || !*arg || d->character == NULL)
    return;

  changeStateTo = STATE(d);
  type = parse_int(arg);

  if (type < 1 || type > NUM_FEATURE_TYPES)
  {
    SEND_TO_Q("That number is out of range.  Please choose again.\r\n\r\n", d);
  }
  else if (!short_desc_feature_allowed(d->character, type))
  {
    write_to_output(d, "Your race cannot select that descriptor type.\r\n");
  }
  else
  {
    d->roleplay_pending.short_description_active = TRUE;
    d->roleplay_pending.short_descriptor_1 = type;
    d->roleplay_pending.short_adjective_1 = 0;
    short_desc_adjectives_menu(d->character, type);

    changeStateTo = CON_GEN_DESCS_ADJECTIVES_1;
  }

  STATE(d) = changeStateTo;
}

void HandleStateGenericDescsAdjectives1(struct descriptor_data *d, char *arg)
{
  int changeStateTo = STATE(d);
  int count = count_adjective_types(d->roleplay_pending.short_descriptor_1);

  if (parse_int(arg) < 1 || parse_int(arg) > count)
  {
    SEND_TO_Q("That number is out of range. Please choose again.\r\n\r\n", d);
  }
  else
  {
    d->roleplay_pending.short_adjective_1 = parse_int(arg);

    SEND_TO_Q("\tY(Press enter to continue)\tn", d);
    changeStateTo = CON_GEN_DESCS_MENU;
  }

  STATE(d) = changeStateTo;
}

void HandleStateGenericDescsDescriptors2(struct descriptor_data *d, char *arg)
{
  int changeStateTo;
  int type;

  if (d == NULL || arg == NULL || !*arg || d->character == NULL)
    return;

  changeStateTo = STATE(d);
  type = parse_int(arg);

  if (type < 1 || type > NUM_FEATURE_TYPES)
  {
    SEND_TO_Q("That number is out of range.  Please choose again.\r\n\r\n", d);
  }
  else if (!short_desc_feature_allowed(d->character, type))
  {
    write_to_output(d, "Your race cannot select that descriptor type.\r\n");
  }
  else
  {
    d->roleplay_pending.short_descriptor_2 = type;
    d->roleplay_pending.short_adjective_2 = 0;

    short_desc_adjectives_menu(d->character, type);

    changeStateTo = CON_GEN_DESCS_ADJECTIVES_2;
  }

  STATE(d) = changeStateTo;
}

void HandleStateGenericDescsAdjectives2(struct descriptor_data *d, char *arg)
{
  int changeStateTo = STATE(d);
  int count = count_adjective_types(d->roleplay_pending.short_descriptor_2);

  if (parse_int(arg) < 1 || parse_int(arg) > count)
  {
    SEND_TO_Q("That number is out of range. Please choose again.\r\n\r\n", d);
  }
  else
  {
    d->roleplay_pending.short_adjective_2 = parse_int(arg);

    SEND_TO_Q("\tY(Press enter to continue)\tn", d);
    changeStateTo = CON_GEN_DESCS_MENU;
  }

  STATE(d) = changeStateTo;
}

void HandleStateGenericDescsMenu(struct descriptor_data *d, char *arg __attribute__((unused)))
{
  int changeStateTo;
  int options = 2;
  char *tmpdesc = NULL;

  SEND_TO_Q("Current short description: \tW", d);
  tmpdesc = current_short_desc_for_values(
      d->character, d->roleplay_pending.short_descriptor_1, d->roleplay_pending.short_adjective_1,
      d->roleplay_pending.short_descriptor_2, d->roleplay_pending.short_adjective_2);
  write_to_output(d, "%s", tmpdesc);
  free(tmpdesc);
  SEND_TO_Q("\tn\r\n\r\n", d);
  SEND_TO_Q("Are you happy with this short description?\r\n", d);
  SEND_TO_Q("\r\n", d);
  SEND_TO_Q("0) I want to cancel the short description process for now.\r\n", d);
  SEND_TO_Q("1) I'm happy with it and want to save it to my character!\r\n", d);
  SEND_TO_Q("2) I'm not happy with it and want to start over.\r\n", d);

  if (d->roleplay_pending.short_descriptor_2 == 0)
  {
    SEND_TO_Q("3) I'm not done yet, as I want to add a second descriptor.\r\n", d);
    ++options;
  }

  SEND_TO_Q("\r\n", d);

  write_to_output(d, "What would you like to do? (1-%d):", options);

  changeStateTo = CON_GEN_DESCS_MENU_PARSE;
  STATE(d) = changeStateTo;
}

void HandleStateGenericDescsParseMenuChoice(struct descriptor_data *d, char *arg)
{
  int changeStateTo = STATE(d);
  int x = 0;
  char *tmpdesc = NULL;
  enum roleplay_commit_result commit_result = ROLEPLAY_COMMIT_INVALID_SELECTION;

  switch (parse_int(arg))
  {
  case 0:
    d->roleplay_pending.short_description_active = TRUE;
    d->roleplay_pending.short_descriptor_1 = 0;
    d->roleplay_pending.short_adjective_1 = 0;
    d->roleplay_pending.short_descriptor_2 = 0;
    d->roleplay_pending.short_adjective_2 = 0;

    /* If forced setup, can't cancel - send back to menu */
    if (d->forced_short_desc_setup)
    {
      SEND_TO_Q("\tcYou cannot cancel - you must set a short description before entering the "
                "game.\r\n\tn",
                d);
      SEND_TO_Q("\tY(Press enter to continue)\tn\r\n", d);
      changeStateTo = CON_GEN_DESCS_INTRO;
    }
    else
    {
      roleplay_pending_clear(d);
      changeStateTo = CON_CHAR_RP_MENU;
      SEND_TO_Q("\tcCharacter short description setting cancelled.\r\n\tn", d);
      show_character_rp_menu(d);
    }
    break;

  case 1:
    commit_result = roleplay_commit_short_description(d);
    if (commit_result != ROLEPLAY_COMMIT_OK)
    {
      web_onboarding_report_roleplay_commit(d, commit_result);
      SEND_TO_Q("\tcThat description could not be saved. Your character was not changed.\r\n\tn",
                d);
      changeStateTo = CON_GEN_DESCS_MENU_PARSE;
      break;
    }

    SEND_TO_Q("\tcYour character descriptions are complete.\r\n\tn", d);

    /* If this was a forced setup (from game entry), enter the game now */
    if (d->forced_short_desc_setup)
    {
      int load_result;

      if (character_creation_is_active(d->character) &&
          !character_creation_finish_checked(d->character))
      {
        web_onboarding_set_error(d, WEB_ONBOARDING_ERROR_ROLEPLAY_SAVE_FAILED);
        SEND_TO_Q("\tcThe description was saved, but character creation could not be finalized. "
                  "Please try again.\r\n\tn",
                  d);
        changeStateTo = CON_GEN_DESCS_MENU_PARSE;
        break;
      }

      d->forced_short_desc_setup = FALSE; /* Clear the flag */

      load_result = enter_player_game(d);
      send_to_char(d->character, "%s", CONFIG_WELC_MESSG);

      /* Clear their load room if it's not persistant. */
      if (!PLR_FLAGGED(d->character, PLR_LOADROOM))
        GET_LOADROOM(d->character) = NOWHERE;
      save_char(d->character, 0);

      greet_mtrigger(d->character, -1);
      greet_memory_mtrigger(d->character);

      act("$n has entered the game.", TRUE, d->character, 0, 0, TO_ROOM);

      update_player_last_on();

      changeStateTo = CON_PLAYING;

      if (GET_LEVEL(d->character) == 0)
      {
        do_start(d->character);
        newbieEquipment(d->character);
        send_to_char(d->character, "%s", CONFIG_START_MESSG);
      }
      look_at_room(d->character, 0);
      if (has_mail(GET_IDNUM(d->character)))
        send_to_char(d->character, "You have mail waiting.\r\n");
      if (load_result == 2)
      {
        send_to_char(d->character, "\r\n\007You could not afford your rent!\r\n"
                                   "Your possesions have been donated to the Salvation Army!\r\n");
      }
      show_screen_reader_notice(d->character);
      d->has_prompt = 0;
      REMOVE_BIT_AR(PRF_FLAGS(d->character), PRF_BUILDWALK);

      for (x = 0; x < NUM_CASTERS; x++)
        IS_PREPARING(d->character, x) = FALSE;
    }
    else
    {
      /* Normal path - go to RP menu */
      changeStateTo = CON_CHAR_RP_MENU;
      show_character_rp_menu(d);
    }
    break;

  case 2:
    d->roleplay_pending.short_description_active = TRUE;
    d->roleplay_pending.short_descriptor_1 = 0;
    d->roleplay_pending.short_adjective_1 = 0;
    d->roleplay_pending.short_descriptor_2 = 0;
    d->roleplay_pending.short_adjective_2 = 0;
    changeStateTo = CON_GEN_DESCS_INTRO;
    SEND_TO_Q("\tYPress enter to continue)\tn\r\n", d);
    break;

  case 3:
    if (d->roleplay_pending.short_descriptor_2 == 0)
    {
      changeStateTo = CON_GEN_DESCS_DESCRIPTORS_2;

      SEND_TO_Q("Current short description: \tW", d);
      tmpdesc = current_short_desc_for_values(d->character, d->roleplay_pending.short_descriptor_1,
                                              d->roleplay_pending.short_adjective_1,
                                              d->roleplay_pending.short_descriptor_2,
                                              d->roleplay_pending.short_adjective_2);
      SEND_TO_Q(tmpdesc, d);
      free(tmpdesc);
      SEND_TO_Q("\tn\r\n\r\n", d);
      short_desc_descriptors_menu(d->character);

      SEND_TO_Q("\r\n\tY(Press enter to choose your second descriptor)\tn\r\n", d);
    }
    else
    {
      SEND_TO_Q("You have already set your second descriptor. Please choose another option\r\n", d);
    }
    break;

  default:
    SEND_TO_Q("That is not a valid option. Please choose again.\r\n", d);
    break;
  }

  STATE(d) = changeStateTo;
  if (commit_result == ROLEPLAY_COMMIT_OK)
    web_onboarding_report_roleplay_commit(d, commit_result);
}

char *show_pers(struct char_data *ch, struct char_data *vict)
{
  static char someone_buf[] = "someone";

  if (!CAN_SEE(vict, ch))
    return someone_buf;
  else
  {
    if (has_intro(vict, ch))
      return GET_NAME(ch);
    else
      return which_desc(vict, ch);
  }
  return NULL;
}
