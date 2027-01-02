-- Keep the existing keywords and access levels when updating the monk help.
INSERT INTO help_entries (tag, entry, min_level, auto_generated)
VALUES ('MONK-ABILITIES', 'Monk abilities

Ki Strike is passive. Each rank adds +1 to hit and damage on unarmed
strikes and melee attacks with a Ki Focus weapon. Monks gain a rank at
levels 3, 6, 9, 12, 15 and 18. Ki Strike costs no ki.

Each attack uses its own weapon. If you wield a plain kama in one hand
and a Ki Focus kama in the other, only the Ki Focus kama gets the bonus.
Throwing a weapon does not carry the bonus.

Use ATTACKS PRIMARY and DAMAGE PRIMARY to check your main hand. Replace
PRIMARY with OFFHAND to check your other hand.

KIPOINTS lists your ki abilities and remaining uses. WHOLENESSOFBODY
heals your wounds. Flurry of Blows grants extra attacks.

See also: MONK, KI-DISCIPLINES, WHOLENESS-OF-BODY, MONK-UNARMED-COMBAT
', 0, FALSE)
ON DUPLICATE KEY UPDATE entry = VALUES (entry);

INSERT IGNORE INTO help_keywords (help_tag, keyword) VALUES
('MONK-ABILITIES', 'ki-points'),
('MONK-ABILITIES', 'ki-strike'),
('MONK-ABILITIES', 'kistrike'),
('MONK-ABILITIES', 'monk-abilities'),
('MONK-ABILITIES', 'wholesome'),
('MONK-ABILITIES', 'wholesome-body');

-- KISTRIKE also matches the class overview on existing servers.
UPDATE help_entries
SET
  entry = REPLACE(
    entry, 'additional unarmed attacks per round.',
    'additional unarmed attacks per round.

Ki Strike adds +1 to hit and damage per rank on unarmed strikes and
melee attacks with a Ki Focus weapon. See HELP KI-STRIKE.'
  )
WHERE tag = 'monk' AND LOCATE('HELP KI-STRIKE', entry) = 0;
