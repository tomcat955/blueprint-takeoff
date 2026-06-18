# BlueprintTakeoff — Feature Backlog (missing takeoff tools)

Build order is top-to-bottom. **RULE for every item:** design the *interaction* first —
how it's clicked, how the user actually uses it, and what can go wrong — and get sign-off
BEFORE coding. Most rework so far has been fixing click/selection behavior; this process
is here to stop that.

Status key:  `[ ]` planned · `[~]` designing · `[>]` building · `[x]` done · `[v]` verified by user

## Measurement / quantity
1. `[x]` **Count tool** — BUILT (awaiting user verify). Drop a marker per item, tagged by
   type, auto-tally as EA. *(TOP — biggest gap.)*
2. `[>]` **Area deduction / cutout** — DESIGN LOCKED (building). Dedicated **Deduct** tool draws
   an opening (polygon/rect, like Area) flagged isDeduction; shares Area shape memory; tag =
   the material it cuts; subtracts by designation. Red hatched fill + "−" badge; net SF from one
   calc, agrees in tree/quote/assembly/grand-total. Net floors at 0 (can't over-cut) + red warning
   when deduct>gross; <1 sqft rejected as mis-click; deductions aren't "pieces"; one draw = one undo.
   DB: add `is_deduction` column + migration + 3 readers (silent-overcount risk). DECISIONS (locked):
   dedicated tool; net caps at 0 + warn (not show-negative); tool-only (no Properties checkbox).
   v2: true geometric edge-snap clip; mark-existing-area-as-deduction.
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

### 1. Count tool  — DESIGN LOCKED (building)
Interaction:
- Count toolbar tool (Tool::Count); crosshair cursor; NOT a snap/measure tool (free points, no PPI guard, works on uncalibrated page); action disabled when no page open.
- Single left-click drops one marker at raw mapToScene (no snap). Press goes through the non-pan branch so it can't pan. Double-click de-duped by SCREEN distance + time so a fast double-click never double-drops. Tool stays armed (drop a row of bolts); Esc disarms to Pan/Select.
- Marker = ellipse, ItemIgnoresTransformations, fixed ~6px screen radius, z=51; amber if untyped, fixed per-designation palette color if typed. Hit-test by device-px tolerance + point-distance vs stored marker point (don't rely on scene->items()).
- Type = the active-shape combo, filtered to countDesignations() (shapeType=COUNT, editable so user can type custom). Active type always shown. Per-tool memory: m_lastCountShape (sticky + persisted).
- Tally = dedicated QLabel "Assembly ▸ TYPE: N" (not the shared transient status line).
- One click = one undo (stamp designation onto the TakeoffItem BEFORE AddTakeoffItemCommand).
- Persisted as TakeoffItem kind=Count, one point, qty (default 1), length=0, weight/material cost forced 0. Rolls into the active assembly + QuoteDock as EA.
- Select/delete via Pan/Select + Ctrl (reuses measurementClicked multi-select).

USER DECISIONS (locked): (1) one click = one EA, edit qty in Properties for "many at one spot"; (2) v1 = count-only tally, NO $/each pricing yet; (3) v1 = delete-and-replace, drag-to-move is v2.

v2 backlog: $/each pricing (shapeRatesEach + QuoteDock cost column); drag-to-move (measurementMoved + MoveTakeoffItemCommand + click-vs-drag threshold); ordinal number glyph on markers.
