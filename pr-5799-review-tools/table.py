#!/usr/bin/env python3
"""Aggregates benchmark rounds: best time per program, scenario and size; ratios against the first name.

usage: table.py <dir> <reference name> <name>...
Each file <dir>/<name>.<round>.txt holds lines "<scenario> <size> <ns per call>".
"""
import glob
import os
import sys


def load(directory, tree):
    best = {}
    rounds = {}
    for path in sorted(glob.glob(os.path.join(directory, tree + ".*.txt"))):
        index = int(path.rsplit(".", 2)[1])
        for line in open(path):
            parts = line.split()
            if len(parts) != 3:
                continue
            key = (parts[0], int(parts[1]))
            value = float(parts[2])
            best[key] = min(best.get(key, value), value)
            rounds.setdefault(key, {})[index] = value
    return best, rounds


def main():
    directory = sys.argv[1]
    trees = sys.argv[2:]
    data = {tree: load(directory, tree) for tree in trees}
    reference = trees[0]
    keys = []
    for tree in trees:
        for key in data[tree][0]:
            if key not in keys:
                keys.append(key)
    header = ["scenario", "size"]
    for tree in trees:
        header += [tree + " ns", tree + " MB/s"]
    for tree in trees[1:]:
        header += [reference + "/" + tree, "slower rounds"]
    print(" | ".join(header))
    for key in keys:
        row = [key[0], str(key[1])]
        for tree in trees:
            value = data[tree][0].get(key)
            if value is None:
                row += ["-", "-"]
            else:
                row += ["%.1f" % value, "%.0f" % (key[1] / value * 1000.0)]
        base = data[reference][0].get(key)
        for tree in trees[1:]:
            value = data[tree][0].get(key)
            if value is None or base is None:
                row += ["-", "-"]
                continue
            mine = data[tree][1][key]
            theirs = data[reference][1][key]
            common = [i for i in mine if i in theirs]
            slower = sum(1 for i in common if mine[i] > theirs[i])
            row += ["%.2f" % (base / value), "%d/%d" % (slower, len(common))]
        print(" | ".join(row))


if __name__ == "__main__":
    main()
