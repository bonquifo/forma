"""Generates docs/SHORTCUTS.md from the action registry in src/app/AppActions.cpp,
so the document lists exactly the shortcuts the application binds."""
import re
import sys
from pathlib import Path

root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
src = (root / "src/app/AppActions.cpp").read_text(encoding="utf-8")
pat = re.compile(r'add\("([\w.]+)",\s*tr\("((?:[^"\\]|\\.)*)"\),\s*"([^"]*)",\s*tr\("((?:[^"\\]|\\.)*)"\)')


def unesc(s):
    return re.sub(r"\\u([0-9a-fA-F]{4})", lambda m: chr(int(m.group(1), 16)), s)


groups = {}
for aid, text, sc, cat in pat.findall(src):
    groups.setdefault(unesc(cat), []).append((unesc(text), sc, aid))

lines = ["# FORMA keyboard shortcuts", "",
         "Generated from the application's action registry (`tools/make_shortcuts_doc.py`). "
         "The same list is available inside FORMA with **F1** or **?** (Shortcut help) and every action can be run "
         "from the command palette (**Ctrl+K**). Single-key shortcuts are inactive while a text field has focus.", ""]
for cat, items in groups.items():
    lines += [f"## {cat}", "", "| Action | Shortcut |", "|---|---|"]
    for text, sc, aid in items:
        lines.append(f"| {text} | {('`' + sc.replace('+', ' + ') + '`') if sc else '—'} |")
    lines.append("")
lines += ["## Viewport mouse and keys", "", "| Gesture | Effect |", "|---|---|",
          "| Left drag (empty space) | Box select (Shift adds, Ctrl toggles) |",
          "| Left click | Select atom, bond or object (Shift adds, Ctrl toggles) |",
          "| Right drag / middle drag / Alt + left drag | Orbit |",
          "| Shift + middle drag | Pan |",
          "| Ctrl + middle drag | Zoom |",
          "| Right click | Context menu |",
          "| Drag the plane handle / torsion ring | Move a section plane / rotate the edited torsion (preview until release) |",
          "| Camera pill (orbit, pan, zoom) | Makes left drag orbit, pan or zoom |",
          "| Wheel | Zoom toward the cursor |",
          "| Click a gizmo axis label | Snap the view along that axis |",
          "| G / R, then X/Y/Z, a number, Enter | Typed move / rotate of the selection; Esc cancels |",
          "| Tab | Hide or show the docks (viewport keeps focus) |",
          "| Ctrl + 1 … 4 | Single, split, triple, quad viewports |",
          "| ? | Shortcut help (same as F1) |", ""]
(root / "docs/SHORTCUTS.md").write_text("\n".join(lines), encoding="utf-8")
print(sum(len(v) for v in groups.values()), "actions")
