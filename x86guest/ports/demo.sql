-- the same query on every kernel and ISA in the tab
CREATE TABLE n(i INTEGER PRIMARY KEY, sq INTEGER);
WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM c WHERE x < 20000) INSERT INTO n SELECT x, x*x FROM c;
SELECT count(*), sum(sq) % 1000000007, (SELECT group_concat(i) FROM (SELECT i FROM n WHERE i % 2477 = 0)) FROM n;
SELECT sqlite_version();
