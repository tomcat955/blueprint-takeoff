# BlueprintTakeoff — Feature Backlog (missing takeoff tools)

Build order is top-to-bottom. **RULE for every item:** design the *interaction* first —
how it's clicked, how the user actually uses it, and what can go wrong — and get sign-off
BEFORE coding. Most rework so far has been fixing click/selection behavior; this process
is here to stop that.

Status key:  `[ ]` planned · `[~]` designing · `[>]` building · `[x]` done · `[v]` verified by user

## Measurement / quantity
1. `[~]` **Count tool** — drop a marker per item (bolts, clips, keeper doors, pad eyes,
   hangers, shift-door trucks), tagged by type, auto-tally as EA. *(TOP — biggest gap.)*
2. `[ ]` **Area deduction / cutout** — subtract openings (doors/windows) from an area → net SF.
3. `[ ]` **Copy / duplicate a measurement** — stamp a panel into repeated bays.
4. `[ ]` **"Typical of N" multiplier** — tag one measured item as typ. of N; totals scale.
5. `[ ]` **Angle / pitch tool** — miter angle, rise/run for stairs, raked walls, bevels.
6. `[ ]` **Diameter / radius / arc** — bends, pipe, curved members.

## Markup (shop drawings / RFIs)
7. `[ ]` **Revision cloud** — circle changes / RFI areas.
8. `[ ]` **Arrow / leader / callout** — point at something with a note.
9. `[ ]` **Dimension tool** — a true dimension line (ext. lines + arrowheads) showing the value.
10. `[ ]` **Highlighter / freehand / shapes** — ink pen, rectangle/ellipse/polygon markup.

## Scale & data
11. `[ ]` **Calibration presets + scale-bar / title-block auto-detect** — pick `3/8"=1'-0"`, verify.
12. `[ ]` **Export measurements / counts to Excel/CSV** — raw quantities out, beyond the quote.
13. `[ ]` **Weld-inch tally + cut list / nesting** — fab quantities (weld in., stock optimize, mesh waste).

## Cross-cutting cleanups (do alongside, separate from new tools)
- `[ ]` Commit the repo to git — lots of uncommitted work; want a restore point before this push.
- `[ ]` Normalize designation case (mesh stored lowercase vs. upper-cased input).
- `[ ]` Rank the "Shape:" combo for new lines (same ranking as the designation field).
- `[ ]` Per-page vs. all-items tree consistency.

---
## Design notes (filled in per feature, before building)

### 1. Count tool
_Design pass in progress (study existing tool interaction → design → adversarial click-bug review)._
