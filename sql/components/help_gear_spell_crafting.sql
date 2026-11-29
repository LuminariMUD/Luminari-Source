-- Player and builder gear-spell help. Mirrors lib/text/help/help.hlp.
START TRANSACTION;

INSERT INTO help_entries (tag, entry, min_level, auto_generated)
VALUES ('CRAFT-IMBUE', 'Usage: craft imbue list
       craft imbue <carried item> <spell name>
       newcraft imbue <carried item> <spell name>

You need Alchemy rank 1 and one magical essence in your inventory. The work
uses the Alchemy disenchant timing and takes at least 12 seconds. Movement,
combat, damage, losing either item, disconnecting, or ACTIVITY CANCEL stops
the work before completion without spending the essence.

Each eligible item can receive one spell. All three gear-spell slots must
be empty. Use a defensive recipe on gear worn on the body, arms, legs, or
head. Use an offensive recipe on a wieldable weapon. The spell stays on
that copy after trade and reload.

CRAFT IMBUE LIST shows the available recipes and their triggers. All crafters
can use the listed 1st-circle recipes. Crafters with an Artificer level can
also use the listed 2nd-circle recipes. Any wearer can use an imbued item.

Crafted spells cast at level 5 with a 1% chance per eligible roll. Defensive
spells target the wearer every five seconds while equipped in a permitted
slot, even outside combat. Offensive spells target a surviving opponent
in the same room on a successful hit with the weapon. No-magic and anti-magic
rooms suppress both triggers.

See Also: CRAFTING NEWCRAFT DISENCHANT', 0, FALSE)
ON DUPLICATE KEY UPDATE entry = VALUES (entry), min_level = VALUES (min_level), auto_generated = VALUES (auto_generated);

INSERT IGNORE INTO help_keywords (help_tag, keyword) VALUES
('CRAFT-IMBUE', 'CRAFT-IMBUE'),
('CRAFT-IMBUE', 'GEAR-SPELLS'),
('CRAFT-IMBUE', 'IMBUE');

INSERT INTO help_entries (tag, entry, min_level, auto_generated)
VALUES ('OEDIT-WEAPON-SPELLS', 'Choose F (Weapon Spells) in OEDIT to author up to three spell rows. Choose the
row, then enter a registered spell ID, positive caster level, chance from
1 to 50 percent, and trigger. Trigger 0 rolls every five seconds and targets
the wearer, including during combat. Trigger 1 rolls when the weapon hits a
surviving target in the same room. The rows are checked in their listed order.

At the spell ID prompt, enter -1 to clear only the selected row. Q cancels
an in-progress row edit. From the spell rows, enter 0 to return to the item
menu, then quit and confirm the save to publish the changes.

See Also: OEDIT-MENU CRAFT-IMBUE', 31, FALSE)
ON DUPLICATE KEY UPDATE entry = VALUES (entry), min_level = VALUES (min_level), auto_generated = VALUES (auto_generated);

INSERT IGNORE INTO help_keywords (help_tag, keyword) VALUES
('OEDIT-WEAPON-SPELLS', 'OEDIT-WEAPON-SPELLS'),
('OEDIT-WEAPON-SPELLS', 'OEDIT-GEAR-SPELLS');

COMMIT;
