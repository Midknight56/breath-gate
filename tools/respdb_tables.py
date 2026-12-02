"""Print table names and row counts without writing to the database."""

import argparse
import sqlite3
from contextlib import closing
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    args = parser.parse_args()
    uri = args.database.resolve().as_uri() + "?mode=ro"
    try:
        with closing(sqlite3.connect(uri, uri=True)) as db:
            names = db.execute(
                "SELECT name FROM sqlite_schema WHERE type = 'table' "
                "AND substr(name, 1, 7) != 'sqlite_' ORDER BY name"
            )
            print("table\trows")
            for (name,) in names:
                quoted = '"' + name.replace('"', '""') + '"'
                count, = db.execute(f"SELECT COUNT(*) FROM {quoted}").fetchone()
                print(f"{name}\t{count}")
    except sqlite3.Error as error:
        parser.exit(1, f"{args.database}: {error}\n")


if __name__ == "__main__":
    main()
