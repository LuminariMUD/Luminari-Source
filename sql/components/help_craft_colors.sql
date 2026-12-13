-- Preserve local crafting instructions and aliases when adding color examples.
UPDATE help_entries
SET entry = CONCAT(RTRIM(entry), CHAR(10), CHAR(10), 'Use HELP COLORCODES for colors in SHORTDESC and ROOMDESC. Keep keywords
plain. Color codes count toward the 100 and 120 character limits. The
visible text must still include the exact material and variant. For example:

  craft shortdesc an @@Gash@@n lyre
  craft roomdesc An @@Gash@@n lyre lies here.

Use @@n to end a color. Any remaining color resets at the end of the text.
Type two at-signs for a literal at-sign.')
WHERE
  tag IN ('crafting', 'craft-extradesc')
  AND entry NOT LIKE '%Use HELP COLORCODES for colors in SHORTDESC%';
