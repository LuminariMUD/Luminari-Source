-- Issue #145. Matches the HARVEST and HARVEST-TOOLS entries in help.hlp.
START TRANSACTION;

INSERT INTO help_entries (tag, entry, min_level, auto_generated) VALUES
('harvest', 'Usage: harvest                      (list what this spot yields)
       harvest <material>           (e.g. harvest copper, harvest low grade hide)
       harvest <material category>  (list its materials)
       harvest <mote category>      (start a mote harvest, e.g. harvest water)
       harvest <node>               (a zone node such as a vein or a tree)
       gather <material|herbs>
       mine <material|crystal|salt|stone>

WILDERNESS
In the wilderness, HARVEST lists each material this terrain and spot can
yield, grouped by category (vegetation, minerals, wood, game) with its grade in
brackets, plus the mote categories (herbs, crystal, water, stone, clay, salt).
A star marks the grades your harvest tools and the richness of the spot
guarantee. A material category such as minerals lists its materials.
Name one material to start work. Mote categories directly start work,
for example GATHER HERBS or MINE CRYSTAL. See MOTES for their yields.

A harvest takes one full round. Nothing is credited until it completes;
moving, damage, combat, or ACTIVITY CANCEL ends it without reward. The roll is
your harvest ability rank (plus talents and the Miner feat) against the
category''s difficulty, which rises five points per grade of the material. On
a success, the material''s grade must be within your quality tier for the
attempt: the highest of the skill roll, the spot''s richness band, and your
best harvest tool. A material above the tier is "beyond your reach" this
time. A success normally credits two to four units to CRAFTMATERIALS,
with extra units possible from the roll or an efficient talent. It
awards 20 + 10 x grade XP to the matching skill: Mining for minerals,
Forestry for wood, Hunting for game, and Gathering for vegetation.
A failed material roll or unreachable grade gives 10 skill XP.
Mote categories pay motes. See MOTES for the yields.

ZONE NODES
HARVEST <node> works a zone node (veins, trees, game areas, cloth plants) for
one round. Completion draws from the node''s own drop table: a storable
material is credited straight to CRAFTMATERIALS (one unit), while gems and
fossil eggs arrive as objects. Only then is the node''s charge spent and the
harvest ability paid. Cancelling costs nothing and leaves the charge; a full
balance or a full inventory refuses the reward and keeps the charge. A node
needs a minimum rank, shown when you are short. It yields less per round than a
wilderness success, but it never fails once you meet its rank and has no grade
limit.

See Also: HARVEST-TOOLS GATHERING MOTES CRAFTING CRAFT-MATERIALS CRAFTSCORE
          TALENTS ACTIVITY', 0, 0)
ON DUPLICATE KEY UPDATE entry = VALUES (entry), min_level = VALUES (min_level),
auto_generated = VALUES (auto_generated);

DELETE FROM
  help_keywords
WHERE
  UPPER(keyword) IN ('HARVEST', 'WILDERNESS-HARVEST', 'GATHER', 'MINE')
  AND help_tag <> 'harvest';

INSERT IGNORE INTO help_keywords (help_tag, keyword) VALUES
('harvest', 'HARVEST'),
('harvest', 'WILDERNESS-HARVEST'),
('harvest', 'GATHER'),
('harvest', 'MINE');

INSERT INTO help_entries (tag, entry, min_level, auto_generated) VALUES
('harvest-tools', 'Harvest tools raise the quality tier of wilderness harvests while carried in
your top-level inventory or equipped. A tool inside a container must be taken
out first.

Tool                      Guaranteed tier   List price
poor harvest tool         1                         50
common harvest tool       2                        500
uncommon harvest tool     3                      2,500
rare harvest tool         4                     12,500
legendary harvest tool    5                     50,000

Jufus the materials vendor sells all five in the Supply Materials Shop of the
Sanctus III crafting district.

Your best tool applies. It is not consumed and does not need to be wielded,
but it must still be with you when the round completes. A material can be
pulled only when its grade is at or below the attempt''s tier, which is the
highest of your skill roll, the spot''s richness, and the tool; so a legendary
tool alone reaches every grade-5 material a spot allows. Tools never turn a
failed roll into a success or make depleted resources available. HARVEST
marks with a star the grades your tools and the spot guarantee.

Zone nodes use their own minimum-rank rule and ignore harvest tools.

See also: HARVEST, CRAFTING', 0, 0)
ON DUPLICATE KEY UPDATE entry = VALUES (entry), min_level = VALUES (min_level),
auto_generated = VALUES (auto_generated);

DELETE FROM
  help_keywords
WHERE
  UPPER(keyword) IN ('HARVEST-TOOLS')
  AND help_tag <> 'harvest-tools';

INSERT IGNORE INTO help_keywords (help_tag, keyword) VALUES
('harvest-tools', 'HARVEST-TOOLS');

COMMIT;
