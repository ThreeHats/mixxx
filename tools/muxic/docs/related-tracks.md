# Related tracks

A relation joins two library tracks that mix well. Mixxx keeps the
relations in its own table, shows them in a sidebar node, and writes a new
relation from the track menu or from a control.

## The table

The DAO makes the table when the database opens. There is no new revision
in `res/schema.xml`.

```sql
CREATE TABLE IF NOT EXISTS muxic_track_relations (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    source_track_id INTEGER NOT NULL REFERENCES library(id),
    target_track_id INTEGER NOT NULL REFERENCES library(id),
    bidirectional INTEGER NOT NULL DEFAULT 0,
    relation_type TEXT NOT NULL DEFAULT '',
    rating INTEGER NOT NULL DEFAULT 0,
    notes TEXT NOT NULL DEFAULT '',
    datetime_added TEXT DEFAULT CURRENT_TIMESTAMP,
    UNIQUE (source_track_id, target_track_id)
);
CREATE UNIQUE INDEX IF NOT EXISTS muxic_track_relations_pair
    ON muxic_track_relations (
        min(source_track_id, target_track_id),
        max(source_track_id, target_track_id));
CREATE INDEX IF NOT EXISTS muxic_track_relations_target
    ON muxic_track_relations (target_track_id);
```

`muxic_track_relations_pair` holds the rule that a pair of tracks has one
row. The `UNIQUE (source_track_id, target_track_id)` of the table only
covers one order of a pair, thus the index covers the other order too.
SQLite 3.9 and later index an expression. The DAO folds a pair that a table
from an older build holds twice, then it makes the index.

| Column | Content |
|---|---|
| `id` | The row key |
| `source_track_id` | `library.id` of the track the relation starts at |
| `target_track_id` | `library.id` of the track the relation leads to |
| `bidirectional` | 0 = one way, 1 = both ways |
| `relation_type` | Free text, for example `mix`, `harmonic_blend`, `mashup` |
| `rating` | 0 to 5. 0 means no rating |
| `notes` | Free text |
| `datetime_added` | UTC, in the SQLite `CURRENT_TIMESTAMP` format |

Both ends are `library.id`, not `track_locations.id`. The dedupe tool of the
muxic hub moves a library row to a new location, and the relation stays.

### Rules

- A pair of tracks has at most one row, in either order. A write of the
  reverse pair updates the row that exists and sets `bidirectional` to 1.
- A relation of a track with itself is refused.
- A purge of a track deletes each relation that has this track at an end.
- The repair step deletes a relation that points at a track which is not in
  `library` any more, and a relation of a track with itself.

## How the hub reads and writes the table

The hub (`hub/muxichub/mixxxdb.py`) can read and write this table while
Mixxx is closed. Mixxx reads the table again at the next start, thus a hub
write needs no reload. To write from Python:

```python
cur.execute(
    "INSERT OR IGNORE INTO muxic_track_relations "
    "(source_track_id, target_track_id, bidirectional, relation_type, rating, notes) "
    "VALUES (?, ?, ?, ?, ?, ?)",
    (source_id, target_id, 1, "harmonic_blend", 4, "long blend"),
)
```

To keep one row per pair, the hub must look for the reverse pair first:

```python
row = cur.execute(
    "SELECT id FROM muxic_track_relations "
    "WHERE source_track_id=? AND target_track_id=?",
    (target_id, source_id),
).fetchone()
if row:
    cur.execute(
        "UPDATE muxic_track_relations SET bidirectional=1 WHERE id=?", (row[0],))
```

To read the tracks that follow a track:

```sql
SELECT target_track_id FROM muxic_track_relations WHERE source_track_id = :id
UNION
SELECT source_track_id FROM muxic_track_relations
    WHERE target_track_id = :id AND bidirectional <> 0;
```

The table has no trigger and no foreign-key action. The hub must delete the
relations of a track that it removes from `library`.

### When the dedupe tool merges two library rows

The dedupe tool of the hub keeps one `library` row (the winner) and removes
the other (the loser). The relations of the loser must move to the winner.

**The field policy.** The row of the winner wins. Where the winner lacks a
field that the row of the loser holds, the winner takes it:

| Field | Result |
|---|---|
| `bidirectional` | 1 when one of the two rows has 1 |
| `relation_type` | The type of the winner, or the type of the loser when the winner has none |
| `rating` | The rating of the winner, or the rating of the loser when the winner has 0 |
| `notes` | The note of the winner, or the note of the loser when the winner has none |

The direction also becomes both ways when the two rows point at the same
other track from opposite ends. Mixxx keeps the direction of a relation in
the order of the two columns, thus a row of the loser that points the other
way makes the relation of the winner go both ways.

**The recipe.** Run these statements in one transaction, with `:loser` and
`:winner` bound to the two `library.id` values.

1. Fold each row of the loser into the row of the winner that holds the same
   other track.
2. `UPDATE OR IGNORE` both ends to the winner. The unique index of the pair
   refuses a row that the winner already holds, in either order.
3. Delete what is left on the loser, then delete a relation of a track with
   itself.

The exact statements are long, thus the hub can run this Python function:

```python
def merge_track_relations(cur, loser_id, winner_id):
    """Moves the relations of the loser to the winner, in one transaction."""
    rows = cur.execute(
        "SELECT id, source_track_id, target_track_id, bidirectional,"
        " relation_type, rating, notes FROM muxic_track_relations"
        " WHERE source_track_id IN (?, ?) OR target_track_id IN (?, ?)",
        (loser_id, winner_id, loser_id, winner_id),
    ).fetchall()

    keep = {}  # other track id -> the row of the winner, as a list
    fold = []  # the rows of the loser
    for row in rows:
        rid, src, tgt, bidi, rtype, rating, notes = row
        if loser_id in (src, tgt) and winner_id in (src, tgt):
            cur.execute("DELETE FROM muxic_track_relations WHERE id=?", (rid,))
            continue
        other = tgt if src in (loser_id, winner_id) else src
        if winner_id in (src, tgt):
            keep[other] = [rid, src, tgt, bidi, rtype, rating, notes]
        else:
            fold.append((other, src, bidi, rtype, rating, notes))

    for other, src, bidi, rtype, rating, notes in fold:
        target = keep.get(other)
        if target is None:
            # The winner has no row for this track: move the row over.
            cur.execute(
                "UPDATE muxic_track_relations SET source_track_id=?,"
                " target_track_id=? WHERE source_track_id=? AND target_track_id=?"
                if src == loser_id else
                "UPDATE muxic_track_relations SET target_track_id=?,"
                " source_track_id=? WHERE target_track_id=? AND source_track_id=?",
                (winner_id, other, loser_id, other)
                if src == loser_id else
                (winner_id, other, loser_id, other),
            )
            continue
        # The winner has a row: fold the fields into it, then drop the row
        # of the loser.
        rid, wsrc, _wtgt, wbidi, wtype, wrating, wnotes = target
        opposite = (src == loser_id) != (wsrc == winner_id)
        cur.execute(
            "UPDATE muxic_track_relations SET bidirectional=?, relation_type=?,"
            " rating=?, notes=? WHERE id=?",
            (1 if (wbidi or bidi or opposite) else 0,
             wtype or rtype,
             wrating or rating,
             wnotes or notes,
             rid),
        )
    cur.execute(
        "DELETE FROM muxic_track_relations"
        " WHERE source_track_id=? OR target_track_id=?", (loser_id, loser_id))
    cur.execute(
        "DELETE FROM muxic_track_relations WHERE source_track_id = target_track_id")
```

The test `TrackRelationMergeTest` in `src/test/trackrelationstorage_test.cpp`
runs the SQL of the recipe against the table. It covers a relation that
moves, a duplicate pair in the same order, a duplicate pair in the reverse
order, opposite directions, a fold of the fields, and a relation of the two
merged tracks. The test is the source of truth for this page.

## The sidebar node

The node "Related Tracks" is next to Crates. It has two groups:

```
Related Tracks
    Related
        Selected track
        Deck 1 ... Deck N
    Suggestions
        Selected track
        Deck 1 ... Deck N
```

- The root node and both group nodes show every track that has a relation.
- A node under "Related" shows the tracks that a relation leads to from its
  reference track: the track chosen in the library, or the track on that
  deck.
- A node under "Suggestions" shows the tracks that fit the tempo and the
  key of its reference track. See Suggestions below.
- The number of deck nodes follows `[App],num_decks`.

Every node of this feature has the normal library columns and five more:
"Relation" (the type), "Relation Rating", "Relation Note", "Direction" and
"Relations" (the count of the relations of that track). The direction is an
arrow: → for one way, ↔ for both ways. The first four columns are empty in
a node that shows no single relation per row. The column set is the same in
each node, thus the table keeps the column layout when the node changes.

"Relation Rating" and "Relations" sort by their number, not by their text.

### Edit a relation

In a node under "Related", three cells are editable:

- **Relation**: a combo box with the types of the table and the types
  `mix`, `harmonic_blend`, `energy_transition`, `mashup` and `double_drop`.
  The box also takes a new type that you type in.
- **Relation Rating**: the star editor of the library rating column, 0 to 5
  stars.
- **Relation Note**: free text.

The cells are read-only in the root node and under "Suggestions", because a
row there carries no single relation.

To change the direction, use "Relate Both Ways" or "Relate One Way" in the
track menu. Mixxx shows the entry that fits the rows you select.

A one-way relation appears under the track at its start only. A both-ways
relation appears under both tracks.

To remove a relation, select its row in a "Related" node and push Remove
(Ctrl+Del). The root node and "Suggestions" have no Remove, because a row
there carries no single relation. To remove every relation of a track, use
"Remove Relations" in the track menu. Above five relations it asks first
and says the count.

The view keeps the search text of each node kind.

## The panel in the library

The panel is a second track table under the library table. It shows the
tracks that go with the tracks on the decks, thus you can browse a crate
and see what goes with what plays at the same time.

The panel lives inside the library area of the skin. A splitter holds the
library table above and the panel below. Pull the handle between them to
give the panel more or less room. The panel follows the library into the
window of its own (View > Library in a Window of its Own).

| What | Where |
|---|---|
| Control | `[Skin],show_related_tracks_panel`, toggle, persistent, starts on |
| Alias of the control | `[Library],show_related_tracks_panel` |
| Menu entry | View > Show Related Tracks Panel |
| Shortcut | Ctrl+8, in `res/keyboard/en_US.kbd.cfg` under `ViewMenu_ShowRelatedTracksPanel` |

With the control at 0 the panel is not there at all and the library table
takes its room. The panel stays when no deck holds a track: it shows an
empty table and the line "No track on a deck". A panel that comes and goes
during a set would move the library table under the hand of the user.

### What the panel shows

One row for each relation of each deck that holds a track:

- The decks come in the order of their numbers. A deck that holds no
  track has no row. The count of the decks follows `[App],num_decks`.
- Under a deck the best relation comes first, then the artist.
- A track that goes with two decks has one row per deck.
- The relation rule is the rule of the node "Related > Deck N": the
  relations that lead away from the track of the deck, and the relations
  that go both ways.

The columns are Deck, Relation, Relation Rating, Relation Note, Artist,
Title, Key, BPM and Duration. To add a column, use the menu of the header,
as in every other track table. The panel keeps its own column layout,
because it has a settings namespace of its own.

A row of the panel behaves like a row of the library table: a double click
loads it as the double-click preference says, drag and drop to a deck
works, and the track menu opens with the right button. The relation
columns are read-only here. To change a relation, use the sidebar node or
the track menu.

The panel has one order: the deck, then the rating of the relation, then
the artist. In "Suggestions" the order is the deck, then the relations of
the deck, then the score of the suggestion (see Suggestions below), then
the artist. A click on the header of the panel sorts nothing, and the
panel takes no sort column from `[Library],sort_column`. The library
table owns that control. The sidebar node keeps its sort by a click.

A track that a different deck holds keeps its row, in both modes, as in
each other view of the library. The track of a deck has no row in the
suggestions of that deck.

### The two buttons of the panel

"Related" shows the relations. "Suggestions" shows the tracks that can go
after the track of each deck:

- First the tracks that a relation leads to, best relation rating first.
  These rows show their relation columns.
- Then the tracks that fit the tempo and the key, with the rules of
  Suggestions below. A track with a relation has one row, with the
  relations.
- A track of the current history playlist has no row. Mixxx makes a
  history playlist at each start, thus this is each track that played in
  this session. "Related" keeps these tracks, and the relations at the
  top of "Suggestions" keep them too.

The panel starts on the button that `[Library] related_panel_suggestions`
holds, which is "Related" until you push "Suggestions" one time.

### The deck buttons

"Live" shows the rows of the live deck, in both modes. It is the button of
a new profile. "All" shows the rows of each deck. "1", "2" and the others
show the rows of that deck only. There is one button for each deck of the
mixer. The names are short, thus the header does not make the library
wider than the skin wants. The panel starts on the button that
`[Library] related_panel_deck` holds.

The live deck is the deck that started to play to the main output last. A
deck plays to the main output while all of these are true:

- `play` is 1 and `mute` is 0.
- The gain of the volume fader, times the gain of the crossfader for the
  side of the deck, is 0.1 or more.

The headphone cue does not count, thus a deck that you listen to with the
fader down does not become the live deck. When the live deck stops and an
older deck still plays to the main output, the older deck is the live deck
again. When no deck plays to the main output, the last live deck stays.
Before the first live deck, the button shows the rows of each deck.

### One selection at a time

Only one of the two tables, the library table or the panel, has a
selection. The track controls act on the table that has it:

- `[Playlist] SelectTrackKnob`, `SelectNextTrack` and `SelectPrevTrack`
- `[Library] MoveUp`, `MoveDown` and `MoveVertical`
- `[ChannelN] LoadSelectedTrack` and `LoadSelectedTrackAndPlay`
- The other `[Library]` controls that act on the selected track: the
  Auto DJ adds, the rating, the color, the BPM lock and `GoToItem`

Thus the library knob of a controller scrolls the panel and loads from it,
with no change to the mapping.

To move between the two tables:

- Click a table. A click in the panel makes the panel active. A click in
  the library table makes the library table active.
- Set `[Library] related_panel_active`. 1 makes the panel active, 0 makes
  the library table active. In a MIDI mapping the control is a toggle
  button: each push changes the table. A script can set 0 or 1.

The table that becomes active gets the keyboard focus. The other table
loses its selection but keeps its current row. Thus a move back selects the
row that it had. A panel with no current row selects its first row, which
is the best suggestion.

If the panel is off, `related_panel_active` 1 shows the panel first. When
the panel goes off, the library table becomes active again.

### The panel and the decks

The panel reads its table again when a deck takes or gives back a track,
when the count of the decks changes, when a relation changes, when the
live deck changes, and when the
tempo or the key of a deck track changes. The analysis of a new track sets
the tempo and the key after the load. A read
waits 150 ms, thus a load of two decks takes one read. A panel that is off
reads nothing and reads one time when it comes back.

A request reads nothing when the decks hold the same tracks as at the last
read, the two buttons are the same, and no relation and no tempo or key of
a deck track changed. After a read
of the same mode and the same deck button, the scroll bar goes back to its
position and the current row goes back to its track, if the track still
has a row. A new mode or a new deck button starts at the top.

Only a write that Mixxx makes reports a change of the relations. A write
that the muxic hub makes in the table shows in the panel at the next deck
change or at the next start of Mixxx.

Each deck change writes the view of the deck mode again: a DROP and a
CREATE on the database connection that the library shares. This throws
away the prepared statements of that connection, thus the read after a
deck change costs more than a read of the library table.

### Config keys

| Key | Content |
|---|---|
| `[Skin] show_related_tracks_panel` | The state of the toggle, 0 or 1 |
| `[Library] related_panel_height` | The height of the panel in pixels |
| `[Library] related_panel_suggestions` | 1 while the panel shows the suggestions |
| `[Library] related_panel_deck` | The deck button: -1 for "Live", 0 for "All", or the deck number |

`[Library] related_panel_active` is a control, not a config key. It starts
at 0 at each start of Mixxx.

## Suggestions

The Suggestions view is one SQL query. There is no background job and
nothing is written.

- Tempo: the tempo distance is the smallest gap, in BPM of the reference
  track, between the reference tempo and the tempo, the double tempo or
  the half tempo of the track. A track at 65 BPM plays as 130 BPM, thus
  for a reference of 128 BPM its distance is 2. A track with a distance of
  more than 25 BPM is not a suggestion.
- Key: the same key, the relative major or minor, or one step in each
  direction on the Camelot wheel. This is the set of
  `KeyUtils::getCompatibleKeys()`, which walks the Circle of Fifths.
  Upstream pull request 16554 by FaithfulSparrow uses the same set to tint
  the library rows by harmonic fit.
- If the reference track has a tempo and a key, both filters apply. If it
  has only one of them, only that filter applies. If it has neither, the
  view is empty.
- The "Relations" column stays empty here. A count of the relations of each
  row costs more than the rest of the query: on a library of 50 000 tracks
  a key-only reference took 1396 ms with the count and 8 ms without it. The
  view needs no index on `library`, because 8 ms is short enough.
- A read of the table waits 150 ms after the selection changes, thus a
  scroll through the library does not run the query on each row.

### The score

The panel puts the best suggestion of each deck first. A higher score is
better:

| Part | Points |
|---|---|
| Each BPM of tempo distance, up to 10 BPM | -1 |
| A tempo distance `d` of more than 10 BPM | `-(d + (d - 10)² / 2)` in total |
| A track rating of 1 to 5 stars | +5 |
| One or more hot cues or saved loops | +5 |
| Each step of energy between the track and the reference track | -1 |
| A track with no energy value | -2 |
| The gap in danceability, for the full range from 0 to 1 | -5 |
| A track with no danceability value | -1 |

Each rating from 1 to 5 gives the same 5 points. A rating of 0 gives
nothing. The main cue, the intro and the outro do not count as a cue,
because the analysis sets them on each track.

Energy and danceability come from `muxic_track_meta`, which the muxic hub
fills (`library-columns.md`). The two parts apply in the panel only. A
reference track with no energy gives no energy part, and the same is true
for danceability. A reference track of energy 6 and a track of energy 8
give -2. A danceability of 0.5 and of 0.7 give -1.

In the panel a relation ranks above each suggestion. The rating of the
relation gives the order of the relations.

Examples for a reference of 128 BPM:

| Track | Score |
|---|---|
| 128 BPM, no rating, no cue | 0 |
| 134 BPM, rated | -6 + 5 = -1 |
| 133 BPM | -5 |
| 140 BPM, with a hot cue | -14 + 5 = -9 |
| 150 BPM | -94 |

The table shows the default values. The page "Related Tracks" of the
preferences sets the tempo range, the key rule and the points, see
[Preferences](#preferences). The sidebar node "Suggestions" uses the same
tempo filter and the same key rule, but it keeps its sort by a click on
the header.

## The track menu

The track menu gets one submenu, "Related Tracks":

- **Relate to Deck N: Artist - Title**. This writes a both-ways relation
  of the track on that deck and each selected track. The type is `mix` and
  the rating is 0. The entry is off when the selection is the track of
  that deck only: a track has no relation with itself.
- **Relate One Way > From Deck N: Artist - Title**. This writes a one-way
  relation from the track on that deck to each selected track, thus the
  selected tracks show in the panel rows of that deck, and the deck track
  does not show in theirs.
- **Relate Both Ways** and **Relate One Way**. These set the direction of
  the relations of the selected rows. They show only in a node under
  "Related", and only the entry that fits the rows.
- **Remove Relations**. This deletes every relation of the selected tracks.
  It shows only when a selected track has a relation, and above five
  relations it asks first.
- **Show Related Tracks**. This opens the node "Related > Selected track"
  with the clicked track as the reference. It needs one selected track.

The preferences can swap the two directions. Then the first entry is
"Relate from Deck N", which writes a one-way relation, and the submenu is
"Relate Both Ways > With Deck N". The preferences also set the type and
the rating of a new relation.

The submenu reads the decks and the relations when it opens, thus the track
menu opens without a query.

## The control

| Control | Type |
|---|---|
| `[Library],relate_active_decks` | Push button |

The control writes a both-ways relation of the tracks on two decks, with
the type `mix`:

1. If exactly two decks play and hold a track, the control relates those
   two decks.
2. If not, and deck 1 and deck 2 both hold a track, the control relates
   deck 1 and deck 2.
3. If not, the control does nothing.

The control is a trigger, thus a controller script sends it with
`engine.setValue("[Library]", "relate_active_decks", 1)` and needs no reset
to 0. A keyboard mapping binds it with a line `relate_active_decks <key>`
under `[Library]` in the `.kbd.cfg` file.

## Preferences

Preferences > Related Tracks holds the settings. The config group is
`[RelatedTracks]`. A change applies immediately: the panel reads its rows
again.

| Setting | Config key | Default | Range |
|---|---|---|---|
| "Relate to Deck" in the track menu | `MenuRelatesBothWays` | 1, both ways | 0 or 1 |
| The control `relate_active_decks` | `ControlRelatesBothWays` | 1, both ways | 0 or 1 |
| Type of a new relation | `DefaultType` | `mix` | Free text |
| Rating of a new relation | `DefaultRating` | 0 | 0 to 5 |
| View at the start of Mixxx | `StartView` | 0, last used | 1 is Related, 2 is Suggestions |
| Deck button at the start of Mixxx | `StartDeck` | -2, last used | -1 is "Live", 0 is "All", or a deck number |
| A deck is live from this fader level | `LiveGain` | 0.1 | 0.01 to 1 |
| Tempo range | `BpmRange` | 25 | 1 to 100 BPM |
| Match the half tempo and the double tempo | `HalfDoubleTempo` | 1 | 0 or 1 |
| Key | `KeyFilter` | 0, compatible keys | 1 is the same key, 2 is off |
| Hide the tracks that played in this session | `HidePlayed` | 1 | 0 or 1 |
| Show the saved relations before the suggestions | `RelationsFirst` | 1 | 0 or 1 |
| A track with a rating gets | `RatingWeight` | 5 | 0 to 100 points |
| A track with a hot cue or a saved loop gets | `CueWeight` | 5 | 0 to 100 points |
| Each step of energy costs | `EnergyWeight` | 1 | 0 to 100 points |
| The full range of danceability costs | `DanceabilityWeight` | 5 | 0 to 100 points |

- A value out of its range gives the default.
- A one-way relation of the control leads from the first of the two decks
  to the second.
- A track with no energy value pays for two steps of energy. A track with
  no danceability value pays for a fifth of the range.
- With `RelationsFirst` at 0, a relation of the deck track gets the score
  of a suggestion. It keeps its row when its tempo or its key does not
  fit, and when the track played in this session.
- `HidePlayed` applies to the panel only.

## Code

| Path | Content |
|---|---|
| `src/muxic/relatedtracks/trackrelation.h` | The relation value type |
| `src/muxic/relatedtracks/trackrelationschema.h` | The table and column names |
| `src/muxic/relatedtracks/trackrelationstorage.{h,cpp}` | The DAO |
| `src/muxic/relatedtracks/relationsuggester.{h,cpp}` | The tempo and key rules and the score |
| `src/muxic/relatedtracks/relatedtrackstablemodel.{h,cpp}` | The table model |
| `src/muxic/relatedtracks/relationtypedelegate.{h,cpp}` | The combo box of the type column |
| `src/muxic/relatedtracks/relationratingdelegate.{h,cpp}` | The stars of the rating column |
| `src/muxic/relatedtracks/relatedtracksmenu.{h,cpp}` | The submenu of the track menu |
| `src/muxic/relatedtracks/relatedtracksfeature.{h,cpp}` | The sidebar node and the control |
| `src/muxic/relatedtracks/decktrack.h` | A deck and the track on it |
| `src/muxic/relatedtracks/relateddeckwatcher.{h,cpp}` | When the panel reads its table again |
| `src/muxic/relatedtracks/panelplacement.{h,cpp}` | The place of the panel in the splitter |
| `src/muxic/relatedtracks/relatedtrackspanel.{h,cpp}` | The panel under the library table |
| `src/muxic/relatedtracks/relatedtrackssettings.{h,cpp}` | The settings and the signal of a change |
| `src/preferences/dialog/dlgprefrelatedtracks.{h,cpp}`, `dlgprefrelatedtracksdlg.ui` | The page of the preferences |
| `src/test/trackrelationstorage_test.cpp` | The DAO tests |
| `src/test/relationsuggester_test.cpp` | The tempo and key rules and the score |
| `src/test/relatedtracksmodel_test.cpp` | The SQL of the views and the edits |
| `src/test/relateddeckwatcher_test.cpp` | The decks and the read policy of the panel |
| `src/test/relatedtrackssettings_test.cpp`, `src/test/dlgprefrelatedtracks_test.cpp` | The settings and the page of the preferences |
| `src/test/panelplacement_test.cpp` | The height of the panel and its toggle |

The fork code is in the namespace `muxic`.

The upstream files that change are `src/library/trackcollection.{h,cpp}`
(the DAO joins the database and the purge), `src/library/library.{h,cpp}`
(the node and the signal `showRelatedTracks`), `src/widget/wtrackmenu.{h,cpp}`
(the menu items), `src/library/basesqltablemodel.{h,cpp}` (two hooks: the
sort expression of a table column and a write into the cache of a row),
`src/library/basetracktablemodel.h` (`data`, `setData` and
`delegateForColumn` are no longer `final`),
`src/library/tabledelegates/stardelegate.h` (`paintItem` is virtual),
`res/mixxx.qrc` (the icon) and `CMakeLists.txt`.

The panel adds five more: `src/skin/legacy/legacyskinparser.cpp` (an
include and five lines at the end of `parseLibrary`, which put the
library widget and the panel in a splitter),
`src/library/tabledelegates/stardelegate.h` (`cellEntered` is virtual),
`src/skin/skincontrols.{h,cpp}` (the control and its alias),
`src/widget/wmainmenubar.cpp` (the View entry) and
`res/keyboard/en_US.kbd.cfg` (the shortcut).

## What is not done

- The relation columns of the sidebar node have no `SortColumnId`, thus a
  controller cannot select them with `[Library],sort_column`. A click on
  the header of the node sorts them.
- A relation can only be made with the track menu or the control. There is
  no way to make one from the Related view itself.
- The Suggestions view does not read the tags or the genre.
- A relation cannot be edited in the panel. The relation columns are
  read-only there.
- The panel has one order and no sort by a click on the header.
- A row that the user picks in the panel does not become the selected
  track of the library. The cover art and the node "Related > Selected
  track" follow the library table only.
- The panel takes no part in the focus chain of `[Library]`. The keyboard
  reaches it with Tab or with a click.
- The QML skin gets no panel. The control, the menu entry and Ctrl+8 are
  there, and they do nothing. Only a skin of the legacy parser has the
  panel.
- The Overview column of the panel draws with the default signal colors.
  The delegate reads the colors from the `WLibrary` above it, and the
  table of the panel stands next to that widget and not under it. The
  column is hidden in the panel, thus this shows only after you put the
  column in with the menu of the header.
