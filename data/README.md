# Data

- `get_solomon.sh` downloads Solomon's 56 VRPTW instances with 100 customers (Solomon, 1987) and 49 detailed
  best-known solutions published by SINTEF, from a pinned commit of github.com/dietmarwo/VRPTW (MIT), and checks
  them against `solomon.sha256`. Files land in `data/solomon/` (git-ignored).
- `bks.csv` is the best-known table from SINTEF's VRPTW benchmark page (100 customers): vehicles first, then
  distance in double precision, rounded to two decimals. r111 uses 1096.73, the value SINTEF's own checker gives.
- `tests/data/` holds a copy of C101 and its SINTEF solution so the unit tests run without downloading anything.

No employer data is used anywhere in this repository.
