# Glyphborn — Game Design Document

**Version** 3.1 — 26 December 2026
**Owner** Anthony Lawrence
**Engine** Damascus Engine (C) · OpenGL renderer · XenoScript (modding only)
**Status** Design; terrain system (Marching Cubes) in development

---

## 0. How to read this

This is Glyphborn after the 23 December 2026 change of perspective. v2.1 was the
top-down, tile-grid game; its text is kept unchanged in the attachment it came
from (`/rool-drive/attachments/cd7waq/GDD.md`). The argument that overturned it is
the consolidated verdict in `/rool-drive/attachments/iq0ba9/message.txt`.

**What v3.0 changed.**

- Perspective is **third-person** — a follow camera behind the character (§5.4).
- Movement is **continuous**, not grid-based, and collision is against geometry (§5.5).
- Combat is **physical**: reach, timing, attacks as animation with a hit window (§5.6).
- Animation is a **first-class system** (§5.7).
- The camera, interiors and `rooms.bin` are re-evaluated for a camera that is *inside* the world (§5.4).
- Terrain is a **Marching Cubes isosurface** in development — caves, overhangs, arches become terrain (§3.4).
- The wire carries continuous movement (§6.3).

**What it did not change** is §11: the engine, the renderer, the handcrafted world,
the editors, the pipeline, the simulation.

**v3.1 (26 December 2026)** records what the world now measures: the European
DEM imported at 27.5 m per sample — 2,746 × 2,168 km, 30,030 regions, 15.75 GB
(§3.4.1). Nothing in the design changed; the numbers it was already arguing
from are now written down.

Anything not settled is marked **[OPEN]** and collected in §15. That list is a
notepad, not a to-do list — nothing in the design depends on it.

---

## 1. High concept

**Glyphborn** is a multiplayer, classless, historical Viking-Age sandbox that blends:

- grounded survival
- deep skill-based progression
- hand-crafted exploration
- player-driven politics
- immersive roleplay systems
- historical authenticity
- symbolic Seer visions (optional path)

Players inhabit a shared Viking world where they define their identity — warrior,
trader, hunter, craftsman, raider, seer, leader, outlaw, wanderer, or something
entirely unique. There are no classes, no predetermined roles, and no forced
character archetypes. Your story is shaped by skill, reputation, relationships
and choice.

Since v3.0, one more sentence belongs here: **the player stands in the world.**
You do not look down at a map piece called a character; you see the back of the
person you have chosen to be, the weather on their shoulders, the hill they are
climbing. Everything in §5 is ordered around that.

---

## 2. Platform & scope statement

Glyphborn is **multiplayer by default**, but **not an MMO**.

### Default experience

- 1–10 player private/co-op worlds
- RP-focused community servers
- Long-term campaign play
- No global backend or persistent MMO shards

### Long-term vision

- Community can create large dedicated servers
- Worlds can grow, evolve and be governed by players
- Player factions form organically
- Entire Viking world (Scandinavia → England → Europe) added across years

The game prioritises **longevity**, **emergent play** and **replayability** over
scripted content.

---

## 3. Setting & world

### 3.1 Time period

10th–11th century (900–1200 AD), the height of the Viking Age.

### 3.2 Regions (long-term)

The full Viking world, expanded gradually:

- Norway
- Denmark
- Sweden
- England (Northumbria, Wessex, Mercia, Danelaw)
- Scotland & Ireland
- Wales
- Frankish territories (France)
- Germanic states
- Baltic routes & Rus trade paths

### 3.3 Cultural tone

- Grounded historical realism
- No magic, no fantasy monsters
- Pagan beliefs treated as cultural worldview
- Glyphs reflect intuition, symbolism, stories, memory and fate
- Political tension between Norse paganism and rising Christianity
- Distinct regional cultures & aesthetics

### 3.4 Terrain — Marching Cubes (v3.0, in development)

Terrain is an **isosurface** extracted with **Marching Cubes** from a 3D field. It
is not a heightmap and not a stack of tiles. What falls out of that is what the
design kept asking for: overhangs, cliff lips, cave mouths, arches, tunnels, mine
galleries, sunken passages — ground you can walk under and roofs you can stand
on. The 23 December test build has a humanoid standing at the mouth of a cave in
a hillside (380 FPS, 2.63 ms; position 6.696, 5.800, 11.296, facing north).

The field is the source of truth; the mesh is what the renderer draws. The same
field is the intended source for ground height and collision.

**Terrain is destructive** (23 December 2026 test build). The field is mutable at
runtime: digging removes volume and the mesh is re-extracted. The test shot shows
a hill hollowed from underneath into a crater ~40 m across, a natural arch
punched clean through the ridge, and an overhanging roof left standing above the
hole (558 FPS, 1.79 ms; position −33.604, 13.587, 17.931). Digging is a brush
against the field, not against the mesh — so a cave, a cellar, a grave, an earth
bank, or a mine gallery is the same operation. This answers one of the questions
this section had left open: deformation exists. What it opens is a design list,
not yet decided:

- **Persistence.** An edited world must save. An edit list (deterministic base
  field + compressed edit deltas per chunk) is cheap to store and to sync; a
  saved copy of every touched chunk is not.
- **Multiplayer.** Digging is the first thing in the game that changes the world
  for everyone. The host owns the field; clients send edit brushes, not meshes.
- **Structures.** Can ground be dug under a player-built floor or a longhouse
  foundation? Does it fall, or is it forbidden? RP griefing is the question.
- **Reversibility.** Whether a player can fill what they dug, and at what cost
  (labour, a tool, a timer).

**At region scale** (23 December 2026, second test build). The field is now a
world-scale field, not one chunk: the camera stands at −62.86, 71.62, −101.33
facing north (414 FPS / 2.42 ms), with the crater from the earlier dig visible
~135 m away on a summit, the arch open to sky; and at −24.19, 48.53, −34.96
facing east (460 FPS / 2.17 ms). Streaming and the brush both hold up at that
size, and the dig reads as a cave mouth from a distance — the first evidence
that digging leaves landmarks.

**The region-scale test is a real elevation raster** (23 December 2026), not
noise, and not a single tile: several elevation rasters downloaded from
OpenTopography were merged in QGIS and exported by the QGIS shell to a `.raw` /
`.hdr` pair, which the engine turns into a heightmap. `England.raw` is
11,194 × 9,665 samples, little-endian int16 metres, sea at 0, no-data −32,768
(24.7% of the file — the mask outside the rotated footprint). The valid
footprint is a rectangle rotated ≈9.5° against the array axes, which is what a
reprojected merge looks like and a single north-up tile does not.

Sample pitch ≈ 70 m, from two landmark checks: Lizard Point to Land's End is
~38 km over ~570 samples, and Lizard Point to the north coast ~724 km over
~9,880 samples. So the valid footprint is roughly 610 × 710 km, and the terrain
is Britain. Below sea level at the Fens and the Wash down to −59 m in a handful
of cells; maximum 1,058 m (Snowdon is 1,085 m on the ground — the summit is
smoothed off by resampling to the common grid). Land is 33–44% of the tile
depending on the sampling step, mean land height 134 m, median 97 m.

Measured on the file: slope 90th percentile 3.4°, 99th 14°, 99.9th 28°,
maximum 40.7°, and only 2.3% of the surface steeper than 10°. The mesher is
reproducing real geography — real drainage, valleys, coastlines — at 414–460
FPS. That validates the pipeline at region scale; it only validates the *place*
for England.

**Regions are authored content, not code.** Because a region arrives as a DEM
through QGIS, a new one is a data job: download, merge, reproject, resample,
export `.raw` / `.hdr`. Nothing in the engine changes. That makes the content
pipeline concrete — and means the Viking-Age world can be built from real
Norwegian elevation data (Kartverket's open DTM, or Copernicus GLO-30) using
the workflow already proven here.

**For the Viking-Age world the same pipeline needs Norwegian ground**, in order
of effect:

- **Relief and slope.** Fjells of several hundred metres, not tens; valley
  walls at 30–45°. Amplitude up by an order of magnitude, wavelength down.
- **A glacial profile.** U-shaped valleys (flat floor, steep sides), cirques,
  arêtes. Cheaper than erosion: ridged noise for the mass, a smoothstep valley
  carve for the floor, a river line along the bottom. A Norwegian DEM
  (Kartverket, or Copernicus GLO-30) is the direct route.
- **Height bands, not slope alone.** Shore rock, grass to ~300 m, heather and
  moor, bare grey rock, snow above the snow line; steep stays rock at any height.
- **Colour.** Grey rock; grass darker, cooler and less saturated. The warm brown
  on the slopes is what makes them read as ploughed field.
- **Water.** Sea plane at y=0 with a fjord cut below it. Norway is a coastline.
- **Trees.** Spruce and birch to a treeline. They give scale; with nothing on
  them, 30 m hills read as downs.
- **Small-scale roughness** so rock is cracked rather than airbrushed, and a
  noise-broken material edge instead of a smooth blend.

### 3.4.1 The size of the world (26 December 2026)

The world is no longer one region. The whole European DEM is imported at
**27.5 m per sample**, a **1:27.5 scale on both axes** — it was 1:70 across and
1:30 up, which drew every slope 2.33× steeper than the ground it came from. The
exaggeration is gone and the terrain is now isotropic.

| | |
|---|---|
| Sample | 27.5 m of ground; one sample is one world unit |
| Region | 512 × 512 samples = 14.08 × 14.08 km = 198 km²; one file, 524,312 bytes (24-byte `GBHM` header + 512² int16) |
| World | 195 × 154 regions = **30,030** → 99,840 × 78,848 samples = 7.87 billion samples |
| Extent | **2,745.6 km east–west × 2,168.3 km north–south = 5.95 million km²** |
| Chunks | 32 units = 880 m: 3,120 × 2,464 = 7.69 million chunk columns (nothing is stored per chunk; a filled copy would be 252 billion voxels) |
| Height | `height_at = v/16` → one step 1.72 m; Mont Blanc (4,808 m) is 175 units; `MAX_STACK` 12 × 32 = 384 units = 10.5 km — 2.2× the highest summit, nothing clipped |
| Streaming | 17 × 17 chunk columns: ±8 chunks = **±7.0 km** around the camera (15 km across); 16 regions cached (8 MB) = 3,170 km² |

**The data, measured.** `data/regions` holds 30,030 `r.<x>.<z>.gbhm` files =
15,745,089,360 bytes, plus `overview.gbov` at 1,201,204 bytes (4 + 30,030 × 40:
one 40-byte record per region, 4 × 4 samples — a 780 × 616 overview). Total
**15,746,290,564 bytes = 14.66 GiB**, 2,645 bytes per km². The import runs in
**5 min 57 s** at 84 regions/s (12 threads, mapped window reads instead of an
`fseek` per row; the row-seek version took six hours) — §13.

**Checked against the map, not the arithmetic.** Land's End to Dunnet Head is
956 km and measures 382 px in the map panel → 2.50 km per px, against the
2,745.6 km the grid implies. The extent is the data's own.

**A day is 48 real minutes** (1:30 of 24 h) — within 9% of the 1:27.5 ground
scale, so a day's walking covers the ground the sun says it should.

The world is 99,840 units across and 78,848 north–south; every travel time,
view distance and walk speed in the design is measured against those two
numbers.

Still to decide — **[OPEN]**:

- ~~Cell size and chunk dimensions; the memory and streaming budget per chunk~~
  **answered 26 Dec 2026**: sample 27.5 m, region 512², chunk 32³, a 17 × 17
  column window, 16 regions cached (§3.4.1).
- Level of detail: whether distant chunks are coarser, and where the switch is.
- Materials: **answered in the test build** — one material byte per sample,
  six kinds (water, sand, dirt, grass, rock, snow), chosen by height, slope and
depth below the surface, and blended per pixel in the shader (§13). The
pipeline's `.gbmat` is not what this path uses yet; whether the shipped
material is textured or stays flat-coloured is still open.
- Collision: extracted from the mesh (the engine already carries collision blob
  sets for geometry), or queried against the field directly.
- Whether the ground can be dug, built on or levelled: **yes, it can** (see
  above). Open instead: its persistence, multiplayer rules, and effect on
  structures.
- How the built layer (§3.5) sits on an isosurface that is not flat.
- How the Mapper and the Steel Editor Suite edit terrain: the field, the mesh, or both.

### 3.5 The hand-built layer

Everything that is not terrain — buildings, settlements, walls, floors,
multi-floor interiors, ships — stays handcrafted. The existing world, its
geometry and format, world streaming, and the Mapper and the Steel Editor Suite
are kept. Terrain is under the world; it does not replace the world.

**[OPEN]** the seam: how a floor meets a Marching Cubes slope — a foundation
skirt, a flattening pass, or an authored pad.

---

## 4. Player experience

### 4.1 Player identity (classless system)

Players choose their identity through:

- skills used
- roles assumed
- clan affiliation
- reputation
- personal deeds

No classes — only **emergent paths**.

Possible identities:

- warrior, hunter, craftsman, raider
- diplomat, trader, hermit, outlaw
- clan leader, skald, or any mix

### 4.2 The Seer path (optional)

Unlocked via:

- rituals
- quests
- glyph stones

Seers gain symbolic visions offering insight & warnings, never magic.

---

## 5. Pillars and systems

### 5.1 Exploration

A handcrafted Viking world designed for RP:

- fjords, forests, mountains, rivers
- multi-floor interiors
- seasonal & weather changes
- travel by foot, horse and longship
- no fast travel
- meaningful, dangerous exploration

*Since v3.0:* the world is walked, not viewed. Ground-level terrain (slope, height,
the cave mouth) and the camera behind the character make distance real. Terrain
is the Marching Cubes isosurface of §3.4.

### 5.2 Survival

Grounded survival:

- hunger & nutrition
- warmth vs exposure
- weather effects
- injury & infection
- fatigue & rest

Survival enhances immersion, not frustration.

### 5.3 Skill progression (no classes)

Skills grow through use, unlocking:

- crafting recipes
- passive bonuses
- advanced techniques

**Combat skills**: Sword, Axe, Spear, Bow, Shield, Stealth, Unarmed, Mounted

**Non-combat skills**: Woodworking, Smithing, Leatherwork, Masonry, Fishing,
Sailing, Tracking, Herbalism, Cooking, Trading, Diplomacy, Leadership, Settlement
Management, Animal Handling

### 5.4 Perspective and camera (v3.0)

Glyphborn is **third-person**.

| | |
|---|---|
| **Camera** | Third-person follow camera behind and slightly above the character |
| **Movement** | Continuous — not grid-constrained |
| **Collision** | Shape-based against world geometry (character capsule; mesh collision) |
| **Combat** | Physical — reach, timing, animation, hit volumes |
| **Terrain** | Marching Cubes isosurface (§3.4) |
| **World** | Handcrafted; retained |
| **Engine & tooling** | Damascus; retained |

The camera rules:

- The character is always on screen. Posture, equipment, facing and gesture are
  part of play, not decoration.
- The camera must not lose the character. It collides with the world and pulls in
  when geometry comes between it and the character.
- Interiors: a roof is a ceiling, not a lid. **[OPEN]** the indoor treatment —
  roof cutaway, wall fade, a camera-valid volume per room, or simply pulling the
  camera closer inside.
- **`rooms.bin`** — the interior/exterior visibility data built for an overhead
  camera — stays in the format for now, but its role is re-evaluated. It no
  longer hides the outside by definition; it is a candidate source of "where the
  camera may go" and "what must be hidden from it". **[OPEN]**
- Awareness in a large fight: an overhead camera gave every participant at once;
  third-person does not. The compensation is mechanical — directional audio,
  wind-up telegraphs in animation, and **[OPEN]** whatever on-screen cue proves
  necessary.
- Aiming: **[OPEN]** whether the camera narrows over the shoulder for a drawn bow
  or a levelled spear, and by how much.
- The costs — animation quality, art repetition at ground level, battle
  readability — are in §12.

### 5.5 Movement and collision (v3.0)

- Position is continuous; the body is a capsule. There is no tile and no snap.
- Locomotion: walk, jog, sprint, strafe, turn in place; wade, swim, climb
  ladders, fall. **[OPEN]** whether there is a jump button at all — a step-up and
  a vault may be more suited to the game than a jump.
- The body is stopped by world geometry: the terrain mesh, walls and floors,
  props, other characters.
- Slopes and steps: a maximum walkable slope and a maximum step height; stairs are
  climbed by geometry. The numbers are **[OPEN]** and will be tuned in the prototype.
- Movement has weight: armour and carried load change speed, acceleration, turn
  rate and stamina.
- The simulation runs fixed-step at 60 Hz on the host with client prediction
  (see §6.3).

### 5.6 Combat (rewritten for third person)

Combat in Glyphborn is **real-time**, **skill-based**, and now **physical**: the
fight happens where the bodies and the weapons are, not on adjacent tiles.

#### 5.6.1 Core combat philosophy

- An attack is an **animation with a hit window**: wind-up, active frames,
  recovery. During the active window the weapon sweeps a volume and hits what is
  in it.
- **Reach** is the weapon's length plus the arm. **Arc** is the shape of the
  attack. **Timing** is when you commit and how long you are open afterwards.
- **Position** is everything it was — distance, facing, height, footing (slope,
  stairs, water) — and who is standing beside you.
- Combat is **deterministic and multiplayer-safe**: hit windows and volumes are
  data, evaluated on the host; the animation is their visible truth, not a
  cosmetic effect.
- Stamina, timing, positioning and facing still define mastery.

#### 5.6.2 Melee

Attacks resolve in the space the weapon actually occupies, relative to:

- the attacker's position and facing,
- the direction of the attack (from input and camera facing),
- the weapon's reach, arc and height,
- the target's body — its capsule and, **[OPEN]**, hit regions (head, torso, limb).

The weapon family keeps its character from v2.1; the numbers are design targets
for the prototype (metres, not tiles):

| Weapon | Attack | Shape |
|---|---|---|
| Sword | Forward slash | A horizontal arc in front, about 1 m reach, at the height of the swing |
| Axe | Cleave | A wider arc, slower, higher stamina cost; hits more than one body if they are inside the arc |
| Spear | Thrust | A narrow line, 2–3 m reach; holds a formation |
| Dagger | Stab | A short cone, fast; bonus from behind |
| Hammer | Overhead | A vertical strike; strongest against a lower target |

**Vertical melee** still matters — attacking up stairs, from a balcony, over a low
wall, down a slope — but now because the weapon volume is in 3D, not because
layers are adjacent.

**[OPEN]** whether a timed parry exists as a distinct mechanic from the shield block.

#### 5.6.3 Blocking & shields

- A shield guards an arc in the direction it faces: fully from the front, partly
  to the side, not at all from behind — and by height, because the shield is a
  physical surface, not a cone on the ground.
- Shield size sets the covered arc and height.
- Holding a shield up costs stamina over time; a blocked blow costs stamina by its weight.
- Shield wall: side-by-side characters overlap their arcs, so a line is real —
  for NPCs and players alike.
- Shield skill improves block timing, stamina cost and coverage.

#### 5.6.4 Dodging

- A dodge is a movement — a step, a lunge, a roll **[OPEN]** which — not a jump
  to a neighbouring tile.
- A brief invulnerability window (0.1–0.2 s), stamina cost, cooldown reduced by
  agility-related skills.
- The dodge obeys collision: you go where there is room.

#### 5.6.5 Stamina & weight

Stamina affects:

- attack speed
- block duration
- dodge responsiveness
- weapon recovery
- sprinting

Armour weight affects:

- movement speed
- stamina drain
- dodge speed

#### 5.6.6 Injuries

Hits may inflict:

- bleeding
- broken bones
- reduced stamina regen
- slowed movement
- impaired ranged accuracy

Healing requires herbalism, bandages, splints or rest. **[OPEN]** whether hit
regions feed specific injuries.

#### 5.6.7 Ranged combat (true 3D projectiles)

Projectiles are physical entities in continuous 3D space:

- launched from the hand, following a ballistic arc under gravity;
- swept for collision along the path — the first thing hit stops them (terrain
  mesh, wall, shield, body), and they may embed;
- genuinely able to pass under bridges, over walls and through windows, because
  that is what the geometry says.

**Projectile types**: arrows, javelins, throwing axes, throwing knives, fire
arrows, sling stones. Each has its own arc, damage, speed and range.

**Elevation effects**:

- shooting downhill: easier, straighter
- shooting uphill: requires more arc and more skill
- high ground = significant tactical advantage

**[OPEN]** whether a bow is aimed by character facing or by hand/sight line.

#### 5.6.8 Aiming indicator

A subtle predicted impact marker appears for the shooter:

- faint circle, dust puff or shimmer
- precision depends on skill
- low skill = wide, uncertain indicator
- high skill = tight, accurate marker

Seers may see light rune hints (optional, symbolic).

#### 5.6.9 NPC combat AI

NPCs fight in the same physical space:

- take high ground and hold it
- ambush at range
- flank through the geometry — around a rock, through a doorway, along a ledge
- climb stairs and slopes
- give ground when stamina runs out
- hold shield walls or spear lines

AI decisions stay deterministic. **[OPEN]** how it navigates: a navmesh built
from the world geometry and the isosurface, or a nav grid sampled from the field.

### 5.7 Animation (v3.0 — a first-class system)

Third-person made animation part of the design rather than a rendering detail.

- **A reusable humanoid foundation.** One skeletal rig; a core set of animations
  every character shares; equipment and clothing layered on top. Not a bespoke
  animation per interaction.
- **Locomotion first**: idle, walk, jog, sprint, strafe, turn in place, slope and
  stair adaptation, swim, climb, fall — blended by speed and direction.
- **Combat**: wind-up / strike / recovery per weapon family (sword, axe, spear,
  dagger, hammer, unarmed, shield, bow). The hit window of §5.6.1 is read from
  the animation's data.
- **Reactions**: hit by direction, stagger, death, crippled limb.
- **Social**: sit, kneel, rest, toast, greet, pray, ritual stance — the gestures RP
  depends on.
- **Scope guard**: start with a small, coherent set — movement, one or two
  attacks per weapon family, block, dodge, hit reaction, sit, greet. Do not build
  a hundred animations before the prototype says the feel is right. **[OPEN]** how
  many emotes are in the first set.

### 5.8 RP & social systems

**Emotes & gestures**

- sitting, kneeling, resting
- toasting & feasting
- greetings
- prayers
- ritual stances

*Since v3.0:* gestures are seen at camera distance, and proximity and facing are
part of every interaction.

**Multi-character interactions**

- duels
- restraints/arrests
- dances
- trials & oaths

**Clans & factions**

- player-created clans
- banners, names, hierarchy (Jarl → Thrall)
- laws, roles, feasts, taxes
- clan identity & politics

**Reputation**

- personal reputation
- clan standing
- regional reputation

**Law & crime**

- outlaw status
- bounties
- trials & punishments
- exile
- wergild (blood price)

### 5.9 Crafting & economy

Authentic Norse crafting:

- forging, woodwork, leatherwork
- masonry & construction
- boatbuilding
- food preservation

Economy is:

- barter-driven
- regional
- social
- trade voyages & markets

### 5.10 Story & narrative

Emergent narrative with light authored arcs.

Themes:

- fate vs free will
- tradition vs faith
- community vs ambition
- honour vs survival

Structure:

- region arcs
- clan stories
- seasonal events
- Seer visions with symbolic clues

---

## 6. Multiplayer design

### 6.1 Philosophy

Multiplayer enhances RP and exploration. Small-scale servers — not MMO.

**Default**: 2–10 players, private or co-op, shared progression.

**Community**: RP towns, creative worlds, war servers, modded expansions.

### 6.2 Player interaction

- group hunting, fishing, raiding
- clan settlement building
- player-run markets
- diplomacy & alliances
- feasts & ceremonies
- player-driven warfare

### 6.3 Continuous movement on the wire (v3.0)

The networking architecture is kept — host-authoritative, 60 Hz, UDP,
client-side prediction with input history and resend, snapshot history,
interpolation delay, drift-corrected blend for remote players. What changes is
what an input and a snapshot carry:

- an input is continuous intent — movement amount and direction, facing, actions
  (attack, block, dodge, interact) — not a tile step;
- the host simulates the capsule against the world; clients predict the same and
  reconcile against the authoritative snapshot;
- remote players are interpolated by position, velocity and facing; turns are
  smoothed, not snapped.

**[OPEN]**

- Collision has to agree on both sides or prediction will fight the host: the
  client needs the same geometry it stands on (streamed chunks, same collision).
- Bandwidth: continuous transforms for up to 10 players at 60 Hz with combat
  state — send every tick, or on change / at a lower rate and interpolate.

---

## 7. Progression

### 7.1 Character progression

Based on:

- skills
- reputation
- relationships
- accomplishments
- clan prestige
- homes & possessions

No levels — only growth through action.

### 7.2 Equipment progression

Grounded, realistic gear:

- leather, mail, gambeson
- wooden round shields
- spears, axes, swords, bows
- durability & weight matter

No magical items.

---

## 8. Activities

Players can:

- raid towns & monasteries
- lead trade voyages
- form clans
- host feasts
- build settlements
- craft ships, armour, tools
- hunt legendary animals
- discover glyph stones
- rule or wander
- become allies or outlaws

---

## 9. Endgame / long-term goals

There is no "ending." Paths include:

- become a Jarl
- lead a powerful clan
- master all crafts
- become a feared raider
- become a wise Seer
- unify regions diplomatically
- create a trade empire
- explore every land
- build generational legends

Designed for years of emergent storytelling.

---

## 10. Roadmap (design-level)

### Phase 0 — the prototype (before anything else is committed)

The consolidated verdict asks for one thing before full implementation: a
character that can walk around the world, interact with it, and make the player
feel like they are standing there.

- Marching Cubes terrain: one hill, one cave, working collision.
- Continuous character: walk, run, collide, slopes, stairs.
- Third-person camera: follow, collision, pull-in, interior handling.
- One weapon and one shield: attack, block, hit, recover.
- One more player on the wire.

The prototype answers one question: does it feel like standing in Glyphborn?

### Phase 1 — Foundational Region

- survival
- crafting
- exploration & combat
- basic RP systems
- skill progression
- one major region (e.g. Norway)

### Phase 2 — Multiplayer RP Expansion

- clans
- diplomacy
- emotes
- reputation
- settlements
- first Seer arc

### Phase 3 — World Expansion I

- Denmark & Sweden
- new biomes & materials
- cultural differences
- seafaring improvements

### Phase 4 — World Expansion II

- England
- monasteries
- Anglo-Saxon towns
- political arcs

### Phase 5+ — Europe, Scotland, Ireland, etc.

A living, expanding Viking world.

---

## 11. What the change does not touch

The switch to third person is concentrated in the player-experience layer. The
foundation is kept:

- Damascus engine
- OpenGL renderer
- handcrafted world
- geometry and world format
- world streaming
- the Mapper and the Steel Editor Suite
- asset pipeline
- XenoScript and the modding platform
- NPC simulation and AI systems
- reputation, relationships, diplomacy and clan systems
- survival, professions, crafting, building and economy
- skeletal animation infrastructure
- the networking architecture (except the payload, §6.3)
- every game system that is not tied to tile-position movement

---

## 12. Risks, and how they are held

| Risk | Why | Guard |
|---|---|---|
| **Scope creep** | Third-person can quietly become a new action game | The prototype is small: minimal viable character first; combat and animations expand only as the game asks. No hundred-animation project, no combo trees, no AAA camera behaviours up front |
| **Animation quality** | A close camera shows every flaw | A small set done well; the humanoid rig and pipeline already exist |
| **Combat readability** | Less overhead awareness in a big fight | Camera distance, directional audio, wind-up telegraphs, feedback tuning |
| **Art repetition** | Tiles that read fine from above show repetition at ground level | Variation, props, terrain, foliage, lighting, texture variation — and the terrain is no longer tile-shaped |
| **Camera & interiors** | Walls, roofs, doorframes, trees, caves | Camera collision and pull-in, roof cutaway / wall fade; `rooms.bin` stays as a candidate asset (§5.4) |

---

## 13. Technical annex — the engine today

Not a design section; the state of the machine the design runs on.

**Engine.** Damascus Engine in C. OpenGL renderer. Content definitions are
registered through registries. There is no scripting layer in the game itself:
XenoScript is the scripting system, and it is for modding only. (mruby belongs
to Blood Runs Red — same engine, different game; Glyphborn does not use it.)

**Assets.** `pack_assets.py` packs `data/` files (`.bin .gbaud .mtx .hdr .gbani
.gbsk .gbmsh .gbmat .locale`) into 4 GB volumes (`data/volumes/data_NNN.dat`) and
writes `asset_map.json`; `embed_data.py` turns that into generated headers/sources
so that a `global_offset` resolves by `offset / 4GB` and `offset % 4GB` through
`platform_get_asset()`. There is no runtime file I/O for assets. Geometry,
collision and tilesets arrive as registry blob sets; skeletons (`.gbsk`), meshes
(`.gbmsh`), materials (`.gbmat`) and animations (`.gbani`) are already in the
same pipeline — a Marching Cubes terrain mesh has a place to go.

**Naming.** Content is addressed by resource location — `namespace:path`, default
namespace `glyphborn` — and looked up in a registry per type (item, texture,
mesh …). One id, different lookups.

**World & authoring.** Handcrafted geometry and world format, world streaming in
chunks; the Mapper and the Steel Editor Suite. *(Terrain integration is the open
work of §3.4.)*

**Animation.** Skeletal animation infrastructure and a humanoid pipeline exist;
skeletons, meshes and animation clips are in the volume pipeline.

**Networking.** Host-authoritative, 60 Hz, UDP; client-side prediction with input
history and resend; snapshot history with interpolation delay; drift-corrected
blend for remote players.

**Saves.** Chunked save files, split by platform (`save_load_linux.c`,
`save_load_windows.c`), with a chunk table, per-chunk version and
skip-unknown-chunks on read.

**Scripting & modding.** XenoScript, the modding platform, content packs.

**Terrain (new).** Marching Cubes isosurface, in development; test build of
23 December 2026 runs a cave in a hillside at 380 FPS / 2.63 ms, and a
destructive (mutable-field) crater with arch and overhang at 558 FPS / 1.79 ms.
From the test code (`mc_mesher.c` 196 lines, `terrain_test.c` 323 lines):

- **Field.** One `uint8` density per sample, `128 + signed distance × 64`, so the
distance is a ±2 m band and saturates beyond it (solid is ≥ 128). Chunk
32³ samples. Fields combine with `min` (solid only where both are solid — how a
cave is carved out of the hill).
- **Mesher.** The 256-row triangle table is *derived at first use*, not
hard-coded: on each cube face, cut off each run of solid corners with a line,
follow the lines into loops, fan each loop. Neighbouring cubes agree because the
rule is orientation-independent. Vertices cached per grid edge; the crossing is
placed at 127.5, never on a sample. Vertex normals from the field gradient
(±1 finite difference at both corners, interpolated along the edge).
- **Brush.** Ray along the view to the first solid sample, then a sphere radius
2.5 m: for each sample in reach, move density toward a target by 48/255 per
tick (0.05 s tick) — a dig or a fill (BUTTON_START = fill). A brush tick
re-meshes every chunk whose bounds (with a 1-sample border) overlap the brush.
- **Verified standalone** (Rool, 23 Dec): one 32³ chunk = ~2,900 vertices,
5,800 triangles, 0.87 ms to build; every triangle wound to face the air side;
no zero-area triangles; interior edges all shared by exactly 2 triangles;
a two-chunk seam has no open edges. All 256 masks produce closed loops and
at most 15 index entries, so the 16-slot row never overflows.
- **Table policy.** The triangle table is not taken from another project (a
three.js lookup was found and rejected on the origin rule). The derived rule
is the source of truth; `build_tables()` was run once to emit the 256 rows to
`Glyphborn/mc_tris.inc` (generated 23 Dec 2026, `static const int8_t
MC_TRIS[256][16]`, 4 KB), so the shipped table is still authored by the rule.
Regenerate rather than hand-edit; keep `build_tables()` as the oracle in debug
builds. Checked on the generated rows: 256/256 close into loops, max 15
entries, each row's edge list is exactly that mask's crossed edges.
- **At region scale (23 Dec 2026).** The field streams as a world-scale field:
  414 FPS / 2.42 ms at (−62.86, 71.62, −101.33) facing north, 460 FPS / 2.17 ms
  at (−24.19, 48.53, −34.96) facing east. The dig from the first test is
  visible as a hole in a summit roughly 135 m away.
- **Region test asset.** `England.raw`: 11,194 × 9,665 int16 samples, metres,
  sea 0, no-data −32,768 (24.7%), max 1,058 m, ~70 m per sample, footprint
  ~610 × 710 km rotated ≈9.5°. Merged from OpenTopography DEMs in QGIS, exported
  by the QGIS shell to `.raw` / `.hdr`. Slope 99th percentile 14°, max 40.7°.
- **Streaming and the world regions (23 Dec 2026).** Regions of 512 × 512
  samples as `data/regions/r.<x>.<z>.gbhm` ("GBHM" header + int16, height =
  value/16), 16 regions cached (least recently used), chunks streamed on a
  17 × 17 column window around the camera (RADIUS 8), up to 12 vertical chunks
  per column, 3 chunks meshed per frame, sculpted chunks kept in an edit table
  (up to 1024 chunks, 32 MB). Spawn at 49677, 34785 — the Lake District. A
  column's vertical span is taken from the lowest and highest sample in its
  window, ±3, widened to cover any edit in the neighbouring columns; a dense
  density buffer with a 1-sample border (35³ for a 32³ chunk) is filled from the
  heightmap and the edit table, then meshed. The field itself is not stored for
  unedited chunks: `density = (height − y) / steep` where `steep = √(1+dx²+dz²)`
  is the heightmap gradient length, which keeps the ±2 m band honest on slopes
  instead of flattening them into steps.
- **At world scale (26 Dec 2026).** `data/regions` holds 30,030 files,
  15,745,089,360 bytes, plus `overview.gbov` (1,201,204 bytes; 780 × 616).
  195 × 154 regions = 99,840 × 78,848 samples at 27.5 m: 2,745.6 × 2,168.3 km,
  5.95 M km², 7.87 billion samples, 15.75 GB. One sample is one unit, so a
  region is 512 units and a chunk 32 (880 m); the density band of ±2 units is
  ±55 m. Import: twelve threads, the source rasters mapped and read as a
  contiguous 768² window (REGION + 2 × 128 margin) rather than 3,072 `fseek`s
  per region — 357 s at 84 regions/s, 193 MB/s, and the disk is the wall (68.9 GB
  moved for 15.75 GB written, because the margin makes every sample read 2.25×).
  The 23 Dec figures were at ~30 m per unit and a 768 × 384 chunk world.
- **Materials (23 Dec 2026).** Six materials — water, sand, dirt, grass, rock,
  snow — chosen per sample by height, slope and **depth below the terrain
  surface**: `depth > 4` rock, `depth > 1.7` dirt (the strata you hit when you
  dig), `h ≤ 0` water, within 2 samples of sea and `h < 1.2` sand, `steep >
  1.55` rock, `h > 27` snow (the snow line), `steep > 1.38` dirt, else grass.
  Because the material map is computed from the heightmap, **not from the
  edit**, digging exposes dirt and then rock without any re-authoring — the
  strata are a function of depth.
  One byte per sample is uploaded per chunk into an R8 texture, laid out as
  `x` across and `y·35 + z` down (35 wide × 1225 tall, `GL_UNPACK_ALIGNMENT`
  set to 1 because rows are 35 bytes), fetched with `texelFetch`. This is the
  2D tile-blending idea — one tile id per cell, blend the neighbouring cells,
  let noise break the edge — transposed to a 3D lattice: no UVs, no atlas, no
  tiling, and it works on vertical and overhanging faces where a projected
  texture would stretch.
- **The blend (shader).** In the fragment shader: clamp the local position to
  0..32, take the 8 surrounding samples and accumulate a trilinear `cover[6]`
  per material (`smoothstep` on the fractional part, not linear); then score
  each material `cover + wander·0.55 + LAYER[m]`, where `wander` is two
  octaves of value noise (0.9 and 3.7 per unit, 65/35) offset per material by
  `m·17.3` so the octaves never correlate, and `LAYER` is a small bias
  (`0.0, 0.01, 0.02, 0.07, 0.04, 0.05`) making one layer lap over another at a
  boundary. Highest score wins. Then: ±7% luminance grain (2.3 per unit), a
  dark rim `×0.82` where the top two scores are within 0.07 (a contact shadow
  between layers), ambient 0.35 + 0.65 · N·L with a fixed light direction, and
  a fog `smoothstep` on horizontal distance to the camera (`u_far` = 256) to
  the sky colour. No textures are sampled other than the material byte.
- **Review notes on the material pass (Rool, 23 Dec).** The shader source
  hard-codes `PAD = 35` and the 32 clamp while C derives `PAD (CHUNK_DIM + 3)` —
  emit those into the source string instead, a mismatch is an out-of-range
  `texelFetch` (silently black), not a compile error. `noise(world * 2.3)` at
  world ≈ 50,000 has a float32 step of ~0.008, fine here but blocky at ten times
  the world; do the lattice in integer world coordinates if Europe-scale grows.
  `BUILD_BUDGET` counts columns *after* the column is built in full — a tall
  column is up to 12 chunk builds in one frame; cap inside `build_column`, one
  vertical chunk per call. Every column rebuild deletes and regenerates its
  buffers and its material texture (2,902-vertex chunks, up to 36 per second
  while moving) — reuse the objects. The edit table stops digging silently at
  1024 chunks. Water is painted on the seabed, not a plane at y = 0. And
  `SNOW_LINE` 27 with `height_at = v/16` puts the snow line at a region value of
  432; the code's comment gives the vertical scale as about 800 m at 1:30, so the
  snow line is a real one (snow on the fells) — that is the vertical mapping
  settled; the horizontal metres per sample is not in the code.
- **The 18:27 shots (Rool review).** Snow caps land on the summits only; rock on
  the shoulders with a dirt ring around it; the estuary shot has a sand band and
  water that read as coast; the fog does the aerial perspective. Two tells left:
  the material boundary is a per-sample staircase (70 m pitch ⇒ 70 m blocks on a
  silhouette; the trilinear cover only rounds the corner), and a hard
  `steep > 1.38` threshold on a noisy gradient leaves isolated leopard-spot
  patches on otherwise gentle ground. Both are the same fix: the slope tests
  belong per pixel in the fragment shader, where the normal already exists
  (`rock` where `|N.y|` is low, `dirt` next), leaving the per-sample byte for
  what really is a property of the sample — depth strata and water.
  Also seen: no cast shadows (a further peak has no shadow on the valley below)
  and water is one flat colour with no depth tint.

---

## 14. Decision log

| Date | Decision |
|---|---|
| 1 Dec 2026 | GDD v2.1 — top-down, true 3D tile grid, tile-adjacent combat |
| 2 Dec 2026 | The perspective question was put to five models and the author: Rool argued top-down (scope, readability, modular art, animation burden); Claude, Grok, Gemini, Copilot and Anthony argued third-person. Recorded in the consolidated verdict |
| 23 Dec 2026 | **Third-person.** Continuous movement, geometry collision, combat rebuilt around reach and timing; camera, animation, rooms/occlusion re-evaluated; world, engine, tooling and simulation kept; prototype first |
| 23 Dec 2026 | **Terrain is Marching Cubes** — an isosurface rather than a heightmap or tile grid (in development) |
| 23 Dec 2026 | **Terrain is destructive** — the field is mutable at runtime; digging, arches and overhangs are demonstrated in the test build |
| 23 Dec 2026 | **No borrowed triangle table.** A three.js lookup was rejected on the origin rule; the table is derived from the face rule now, and a 256-row table generated from the rule ships as `mc_tris.inc` |
| 23 Dec 2026 | **Region-scale test uses real merged DEM data** (`England.raw`, OpenTopography → QGIS → raw/hdr) — the England look of the shot is the data, not the generator. **Regions are authored data, not code** |
| 23 Dec 2026 | **Terrain materials: six-material splat from one byte per sample** (water/sand/dirt/grass/rock/snow by height, slope and depth), blended in the shader — the 2D tile-blending idea transposed to the 3D lattice; strata come free from depth |
| 23 Dec 2026 | **Materials stay a shader for now; textures later through the same lattice blend.** The six flat colours read well and are the fallback; the plan is to replace the colour ramp, not the blending — the cover weights, the per-material wander and the rim stay, and each material gains an albedo sampled in world space (triplanar) |
| 23 Dec 2026 | **Correction: Glyphborn has no mruby.** XenoScript is its only scripting system and is for modding only; mruby is Blood Runs Red's game layer, on the same Damascus engine |
| 26 Dec 2026 | **World scale 1:27.5 on both axes** — the European DEM at 27.5 m per sample: 195 × 154 = 30,030 regions, 99,840 × 78,848 samples, 2,745.6 × 2,168.3 km (5.95 M km²), 15.75 GB. Relief no longer exaggerated (was 1:70 across, 1:30 up). A day is 48 min |
| 26 Dec 2026 | **The world is one measured object** — extent, region grid, streaming radius and file size are recorded in §3.4.1, checked against landmarks in the map panel (2.50 km/px) rather than left to the arithmetic |

---

## 15. Questions still open — a notepad

| # | Question | Area |
|---|---|---|
| A | Terrain cell size, chunk dimensions, streaming and memory budget | Terrain |
| B | LOD: whether distant chunks are coarser, and at what distance | Terrain |
| C | ~~Terrain materials: per-biome, slope/height blending, or authored~~ Answered in the test build: six materials by height/slope/depth, one byte per sample, blended in the shader. Open: **when** the flat colours give way to albedo textures (same lattice blend, triplanar sampling), and which tile size and set | Terrain |
| D | Collision: extracted from the mesh, or queried against the field | Terrain |
| E | ~~Whether the ground can be deformed (dig, level, build)~~ Answered: yes, destructive terrain works. Open: persistence, multiplayer rules, structures, refilling | Terrain |
| F | How floors and buildings sit on an isosurface slope | World |
| G | How the Mapper / Steel Editor Suite edit terrain | Tooling |
| H | Whether there is a jump at all; walkable slope and step height | Movement |
| I | Whether the camera narrows over the shoulder for bows and spears | Camera |
| J | The indoor camera treatment, and what becomes of `rooms.bin` | Camera |
| K | Whether a timed parry exists apart from the shield block | Combat |
| L | Whether hit regions (head, torso, limb) feed damage and injuries | Combat |
| M | Dodge: step, lunge or roll | Combat |
| N | Whether a bow is aimed by facing or by a sight line | Ranged |
| O | Navigation for NPCs: navmesh or nav grid; how it is generated | AI |
| P | How many emotes / gestures are in the first animation set | Animation |
| Q | Client-side collision agreement and the transform send rate | Multiplayer |
| R | What makes a region read as Norway — relief scale, glacial profile, height bands, water, trees | Terrain look |
| S | Which elevation source for the Viking regions (Kartverket DTM, Copernicus GLO-30, or generated), and the attribution terms each needs | Terrain data |
| T | ~~How the loader maps grid to world~~ Answered 26 Dec 2026: 27.5 m per sample on both axes (1:27.5), one sample = one unit, `height_at = v/16` → 1.72 m per step (§3.4.1) | Terrain data |
| U | ~~How the loader treats no-data −32,768~~ Answered: `height_at` returns 0 (sea level) for −32,768 and for missing regions | Terrain data |

---

## 16. The one-sentence version

**Glyphborn's world was originally designed to be viewed from above, but the game
it has become is designed to be lived in from within.**
