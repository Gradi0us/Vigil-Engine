.bail off
.mode list
PRAGMA journal_mode=WAL;
CREATE TABLE t(id INTEGER PRIMARY KEY, ten TEXT, so REAL, nhom INT);
WITH RECURSIVE c(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM c WHERE i<100000)
  INSERT INTO t SELECT i, 'tên '||(i*7919%100003), i*1.5/7.0, i%97 FROM c;
CREATE INDEX t_nhom ON t(nhom, so); CREATE INDEX t_ten ON t(ten);
ANALYZE;
SELECT count(*), sum(so), avg(so), min(ten), max(ten) FROM t;
SELECT nhom, count(*), round(sum(so),3) FROM t GROUP BY nhom ORDER BY 3 DESC LIMIT 10;
SELECT a.id, b.id, a.ten FROM t a JOIN t b ON a.ten=b.ten AND a.id<b.id ORDER BY a.id LIMIT 5;
SELECT id, ten, sum(so) OVER (PARTITION BY nhom ORDER BY id) FROM t WHERE nhom=5 LIMIT 5;
EXPLAIN QUERY PLAN SELECT * FROM t WHERE nhom=3 AND so>10 ORDER BY so;
BEGIN; UPDATE t SET so=so+1 WHERE nhom<10; DELETE FROM t WHERE id%13=0; COMMIT;
BEGIN; DELETE FROM t; ROLLBACK;
SELECT count(*), printf('%.10f', sum(so)), total(so) FROM t;
CREATE VIRTUAL TABLE v USING fts5(noi); INSERT INTO v SELECT ten||' chữ '||nhom FROM t WHERE id<5000;
SELECT count(*) FROM v WHERE v MATCH 'chữ AND 42';
CREATE VIRTUAL TABLE r USING rtree(id,x0,x1,y0,y1); INSERT INTO r SELECT id, so, so+1, nhom, nhom+1 FROM t WHERE id<3000;
SELECT count(*), sum(id) FROM r WHERE x0>100 AND x1<300 AND y0>10 AND y1<50;
SELECT json_extract('{"a":[1,2,{"b":"ệ"}]}','$.a[2].b'), sin(1.0), exp(10), log(7), 1e308*10, 9007199254740993, 0.1+0.2;
SELECT hex(sqlite_version()), upper('abc'), like('a%','ABC'), 'x'||char(7879), unicode('ệ'), date('2024-02-29','+1 year'), strftime('%s','2001-01-01');
PRAGMA integrity_check;
VACUUM; PRAGMA wal_checkpoint(TRUNCATE);
SELECT * FROM khong_co;
.schema
.mode json
SELECT * FROM t WHERE id IN (1, 99999);
.mode box
SELECT * FROM t LIMIT 3;
.output ra.txt
SELECT * FROM t WHERE id % 1000 = 1;
.output
.dump sqlite_stat1
