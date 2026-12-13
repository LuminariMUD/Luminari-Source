-- Player and builder gear-spell help. Mirrors lib/text/help/help.hlp.
START TRANSACTION;

INSERT INTO help_entries (tag, entry, min_level, auto_generated)
VALUES ('CRAFT-IMBUE', 'Usage: craft imbue list
       craft imbue <carried item> <spell name>

You need base Alchemy rank 1 and one magical essence in your inventory.
See ALCHEMY for ways to earn the first rank. DISENCHANT can produce an
essence if the crafter''s Alchemy is high enough for the source item.
You can also use an essence another crafter gives you.

The item must have all three gear-spell slots empty. A defensive recipe
uses gear wearable on the body, arms, legs, or head. An offensive recipe
uses a wieldable weapon. CRAFT IMBUE LIST shows the recipes and their
triggers. All crafters can use first-circle recipes. A level in Artificer
also opens second-circle recipes.

Stand out of combat with a free hand. Work takes at least 12 seconds.
Moving, combat, damage, losing either item, disconnecting, or ACTIVITY
CANCEL interrupts it before the essence is spent. A completed imbue
stays on that copy after trade and reload.

Each eligible roll has a 1% chance to cast the spell at level 5.
Defensive gear rolls every five seconds while worn in an eligible
slot and targets the wearer. An offensive weapon rolls after a
successful hit and targets the surviving opponent. No-magic and
anti-magic rooms suppress both triggers.

See Also: CRAFTING ALCHEMY CRAFTSCORE ESSENCE DISENCHANT ACTIVITY', 0, FALSE)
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
