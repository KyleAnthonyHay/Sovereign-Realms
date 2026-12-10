#!/usr/bin/env python3
"""Reads a material's or material function's .t3d (Tools/ninja/fnl_matdump.py) as a list of its expressions, each
with what feeds it, so a graph can be followed without the editor:

    python Tools/ninja/t3d_graph.py <file.t3d>                 every expression: name, class, its own values, its inputs
    python Tools/ninja/t3d_graph.py <file.t3d> --from <name>   only what feeds that expression (a tree, depth first)
        [--depth N]   how deep the tree goes (12)

An input is printed as  pin <- Name[.output]  and a node's own values as  key=value  (parameter names, defaults,
constants, a custom node's code, a comment's text).
"""
import re
import sys

OWN = ("ParameterName", "DefaultValue", "R", "G", "B", "A", "Constant", "ConstA", "ConstB", "Const", "Code", "Text", "Desc", "InputName", "OutputName", "Texture",
       "MaterialFunction", "SamplerType", "Exponent", "ConstExponent", "MinDefault", "MaxDefault", "CoordinateIndex", "UTiling", "VTiling", "SpeedX", "SpeedY",
       "ConstCoordinate", "WorldPositionShaderOffset", "DefaultValueOn", "Period", "bIgnorePause", "ConstAlpha", "Value", "Function", "Description", "SortPriority")


def parse(path):
    nodes, order, cur = {}, [], None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            s = line.strip()
            m = re.match(r'Begin Object (?:Class=(\S+) )?Name="([^"]+)"', s)
            if m:
                name = m.group(2)
                cur = nodes.setdefault(name, dict(cls="", own={}, ins=[]))
                if m.group(1):
                    cur["cls"] = m.group(1).split(".")[-1].replace("MaterialExpression", "")
                    order.append(name)
                continue
            if s == "End Object":
                cur = None
                continue
            if cur is None or "=" not in s:
                continue
            key, val = s.split("=", 1)
            refs = re.findall(r"Expression=\"?[^'\"]*'([^'\"]+)'\"?(?:,OutputIndex=(\d+))?", val)
            if refs and not key.startswith("Expression"):
                pins = re.findall(r"InputName=\"([^\"]*)\"", val)
                for i, (r, o) in enumerate(refs):
                    pin = key if len(refs) == 1 else "%s[%s]" % (key, pins[i] if i < len(pins) else i)
                    cur["ins"].append((pin, r.split(":")[-1], o or "0"))
            elif key.split("(")[0] in OWN:
                cur["own"][key] = val[:400]
    return nodes, order


def show(name, n):
    own = " ".join("%s=%s" % (k, v) for k, v in n["own"].items())
    ins = "  ".join("%s<-%s%s" % (p, r, "" if o == "0" else "." + o) for p, r, o in n["ins"])
    return "%-38s %-26s %s | %s" % (name[-38:], n["cls"][:26], own[:300], ins)


def main(argv):
    nodes, order = parse(argv[0])
    if "--from" in argv:
        depth = int(argv[argv.index("--depth") + 1]) if "--depth" in argv else 12
        seen = set()

        def walk(name, d):
            n = nodes.get(name)
            if not n:
                return
            again = name in seen
            print("%s%s%s" % ("  " * d, show(name, n), "   (above)" if again else ""))
            if again or d >= depth:
                return
            seen.add(name)
            for _, r, _ in n["ins"]:
                walk(r, d + 1)
        walk(argv[argv.index("--from") + 1], 0)
        return
    for name in order:
        if nodes[name]["cls"] not in ("Comment", "Reroute") or "--all" in argv:
            print(show(name, nodes[name]))


if __name__ == "__main__":
    main(sys.argv[1:])
