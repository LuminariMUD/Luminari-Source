-- Verify player access, both spellings, and the existing MONK cross-reference.
SELECT
  'ki_strike_rules' AS check_name,
  IF(COUNT(*) = 1, 'PASS', 'FAIL') AS result
FROM help_entries
WHERE
  tag = 'MONK-ABILITIES'
  AND min_level = 0 AND auto_generated = FALSE
  AND LOCATE('+1 to hit and damage on unarmed', entry) > 0
  AND LOCATE('melee attacks with a Ki Focus weapon', entry) > 0
  AND LOCATE('Ki Strike costs no ki', entry) > 0;

SELECT
  'ki_strike_keywords' AS check_name,
  IF(COUNT(DISTINCT keyword) = 6, 'PASS', 'FAIL') AS result
FROM help_keywords
WHERE
  help_tag = 'MONK-ABILITIES'
  AND keyword IN ('ki-strike', 'kistrike', 'monk-abilities', 'ki-points', 'wholesome', 'wholesome-body');

SELECT
  'ki_strike_keyword_owners' AS check_name,
  IF(COUNT(*) = 0, 'PASS', 'FAIL') AS result
FROM help_keywords AS k
LEFT JOIN help_entries AS h ON h.tag = k.help_tag
WHERE
  k.keyword IN ('ki-strike', 'kistrike') AND k.help_tag <> 'MONK-ABILITIES'
  AND NOT (
    k.keyword = 'kistrike' AND k.help_tag = 'monk'
    AND LOCATE('HELP KI-STRIKE', COALESCE(h.entry, '')) > 0
  );
