#!/usr/bin/env python3
"""Build number book-keeping for build.sh. State lives in version.json (major.minor.build + time of the last build).

  version.py next          print the version the next build will carry, e.g. 1.1.101 (changes nothing)
  version.py bump          allocate the next build number: build += 1, built = now; print it (build.sh calls it before it compiles, so a failed build still used its number)

major and minor are edited by hand in version.json."""
import json, os, sys, time

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "version.json")


def load():
    with open(PATH) as f:
        return json.load(f)


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    v = load()
    if cmd == "next":
        print(f"{v['major']}.{v['minor']}.{v['build'] + 1}")
    elif cmd == "bump":
        v["build"] += 1
        v["built"] = time.strftime("%Y-%m-%d %H:%M:%S")
        tmp = PATH + ".tmp"
        with open(tmp, "w") as f:
            json.dump(v, f, indent=2)
            f.write("\n")
        os.replace(tmp, PATH)
        print(f"{v['major']}.{v['minor']}.{v['build']}")
    else:
        sys.exit(__doc__)


main()
