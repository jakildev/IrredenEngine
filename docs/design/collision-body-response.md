# Collision response between moving bodies

`COLLISION_RESPONSE` stops a moving body on fixed solids and on its floor
plane. This note covers the opt-in step after that, in which bodies stop, push
and rest on each other. The code is `IRPrefab::Collision::BodyContactSolver`
(`engine/prefabs/irreden/update/body_contact_solver.hpp`), fed and written back
by the system's `endUpdate`. +z is down, so a support lies at a larger z.

## Opting in

`C_BodyContactResponse` is an empty tag on a `C_CollisionResponse` body. A pair
responds when both bodies carry it, both colliders are solid, and **each mask
selects the other's layer**. Any other pair of bodies passes through, exactly as
without this feature. The tag is saved, and Lua attaches it as
`C_BodyContactResponse.new()`.

A scene with no tagged body gathers no rows and tests no pairs. The per-body
tick of an untagged body is the one it always was.

## One tick

The solver sees every tagged body dispatched this update, after the floor and
the solids have resolved it, plus the tagged bodies near one that no dispatch
visits, as obstacles: sleepers, and bodies whose
[cadence class](#bodies-of-several-cadence-classes) is not due. It runs once an
update, on the main thread, with the pair search and classification spread over
the workers.

1. **Sort.** Bodies are ordered by what they are and where they are, lowest
   first. The entity id splits only bodies equal in every other way. Nothing
   later depends on creation order, archetype order or worker count.
2. **Find pairs.** One swept evaluation for each eligible pair whose reach boxes
   meet, so at most N(N-1)/2.
3. **Hold the supported.** Bottom-up, a body pressed slowly onto a supported
   body stops on its top face.
4. **Classify** each pair over the tick (below).
5. **Advance** each component to its first contact.
6. **Exchange velocity** over every contact met there.
7. **Repair** whatever still overlaps.

### The swept interval

Both bodies travel in a straight line over the same tick, so the pair overlaps
during the intersection of three per-axis time intervals. Only that
intersection counts. Paths that cross at different times never touch: A from
(-2, 0) to (2, 0) and B from (0, -10) to (0, 1) both arrive, with no contact, no
impulse and no record.

The stop is one shared fraction of the tick, the earliest contact in a
**component**: the moving bodies whose paths may cross, joined transitively.
Every body in it stops at that fraction. Straight-line motion to a common time
no later than the first contact cannot create an overlap, which per-pair stops
cannot promise. The cost is that one hit delays the rest of its component by the
remainder of the tick.

A body that does not move this tick joins no component. Its place is the same at
every fraction, so each mover may treat it as fixed. Without this a resting pile
would link every mover that touches it, and one hit would stop them all.

### Contact at time zero

Faces within the response's 8-ULP tolerance are touching. Three cases follow,
read from the motion over the tick:

| Class | Test | Result |
|---|---|---|
| Approaching | The pair would overlap later in the tick | A hit at time zero: no movement in, velocity exchanged |
| Held | The faces still touch at the final positions | Positions kept bit for bit, the contact goes on, no impulse |
| Separating | Neither | Both endpoints are reached, and a held contact ends with one exit |

A touching body that slides off the side is separating: its path never overlaps.
The tolerance classifies contacts. It moves a body only to put the faces of a
held pair back together, by at most that tolerance, because two bodies that
travel together round separately and the error would otherwise build up into an
overlap.

### The normal

A contact has one normal: the last axis to close. On a tie the order is
**z, x, y**, the order the solid response resolves in. So (-2, -2) → (2, 2)
against (2, 2) → (-2, -2) stops at (∓0.5, ∓0.5) with an x normal, and only the x
velocities swap. A diagonal normal would need a corner shape that boxes lack.
Reflecting both axes would apply two impulses for one contact.

### Velocity

Bodies have **equal unit mass**, whatever their size. A pair uses the larger of
its two restitutions and the geometric mean of its two frictions. Friction
removes that share of the tangential slip, half from each body, so it keeps
their common velocity.

Every contact reads the velocities from before any of them, and all changes
apply together in the sorted order. When a face carries several contacts, the
normal impulse is divided by their number. Friction is divided by the body's
number of contacts. Both keep the total energy from rising, at the price of
undershooting a many-body impact within one tick.

### Support and rest

A body is **supported** when its floor, a solid or a supported body holds it up.
The sort visits a support before what stands on it, so one pass is enough for a
stack of any height. A supported body takes no velocity along its support
normal, so whatever lands on it bounces as it would on a solid.

A press slower than `restSpeed_` is a held constraint, not an impact. It neither
stops the component nor wakes a sleeper, and friction is measured against the
support's velocity. That is how a pile under gravity stays bit-identical.

### Repair

A sweep cannot separate bodies that start a tick overlapping: spawned inside
each other, teleported, or resized. Each is placed **once**, lowest first. One
that overlaps a body already placed, or an obstacle, moves straight up to the
first place clear of all of them. A placed body never moves again, so there is
no iteration and no convergence question, and N bodies cost at most N(N-1)/2
accepted-body tests (8,128 at 128).

A lift never changes x or y, so the bodies in a body's way come from one query of
a grid filed by x and y alone, built only in a tick that repairs something.

The consequence is deliberate: **repair may teleport**. A body may be lifted by
the height of a pile, or out of the top of an enclosure. It keeps its velocity.
Escaping sideways or downward would need a search, and could push a body
through a floor.

## Probe readings

A relaxation solve was tried first, on the scenes that now make up
`CollisionBodyResponseRepairTest`. It left overlaps in the walled pit (seed 997)
and needed passes in proportion to the length of a chain. The accept-once repair
on the same scenes:

| Scene | Bodies | Overlaps left | Placements |
|---|---|---|---|
| Walled pit, seed 997 and seeds 0 to 199 | 8 | 0 | At most one each |
| Chain | 16 and 128 | 0 | At most one each |
| Support stack | 128 | 0 | At most one each |
| Dense cloud, with and without a floor | 128 | 0 | At most one each |
| Coincident boxes | 128 | 0 | At most one each |
| Body inside a fixed box | 1 | 0 | One, out of the top |

## Contact records

The response owns a resolved pair's contact, in the buffer solids already use.
Each listening side gets one record, marked as resolved, and detection drops its
own finding of the same pair. Held pairs are submitted again every tick, as held
solids are, so a listener sees one enter, then stays, then one exit. Lua's
unordered pair raises one enter and one exit, whichever side listens, or both.

## Bodies of several cadence classes

A body of [cadence class](cadence-classes.md) c moves every kth update, by k
updates of travel. The scheduler gives the response one dispatch for each due
class. Each only resolves its own rows against the solids, over its own
interval; the last one of the update (`IRSystem::lastDispatchClass`) solves the
bodies of every due class together.

| Point | Rule |
|---|---|
| Two bodies due in one update | Each goes from its last pose to its new one over the same fraction of the update, whatever its interval. Every body is where it was at the end of the last update when that fraction is 0, so the stop argument above holds across classes |
| A body whose class is not due | Stands: an obstacle at the pose the response last left it at, never moved. A hit changes its velocity at once, and it moves with that when its class is due |
| A supported standing body | Pushes nothing with the fall gravity has given it since it was last due, so what stands on it stays bit-identical |
| A contact's clock | The faster class among the pair's awake bodies: its next dispatch tests the pair again. Detection keeps the contact until then |
| Sleep | Counts each body's own dispatches, and is decided once an update for every class |
| An update with no tagged body due | Runs no batch |

The error is the one the [pair rule](cadence-classes.md#the-error-of-a-contact-between-classes)
already has: a contact is off by at most the slow body's travel over its
interval, k × v × dt. No update ends with two tagged bodies overlapping.

The index files a mover where it was integrated to, before the response moved
it, so a standing body is looked up in a grid of its final pose. That grid is
filed once per dispatch of its class.

## Sleep

A sleeping body counts as a support once it is asleep, so a pile falls asleep
from the bottom, one layer per `kCollisionSleepRestTicks`. A hit or a repair
against a sleeper wakes it, the bodies it sleeps on and whatever sleeps on any
of them. The wake wins over a sleep request in the same update. A held contact
wakes nothing. [`collision-sleep.md`](collision-sleep.md) has the rest.

## Cost

`IRCollisionOverlapDemo --scale-stress --scale-mode response-bodies`, Release on
an Apple silicon Mac, 600 updates, one run each. These are single unguarded
readings, for scale and not as a gate.

| Scene of 10,000 bodies | Workers | `CollisionResponse` average | Slowest tick |
|---|---|---|---|
| 1,000 moving, none opted in | inline | 0.34 ms | 0.54 ms |
| 1,000 moving, all opted in | inline | 5.8 ms | 8.9 ms |
| 1,000 moving, all opted in | automatic | 3.4 ms | 6.2 ms |
| All moving, 5,000 repairs in the first tick | inline | 4.8 ms | 10.6 ms |

Every awake opted-in body is a row, moving or not, and most of the time is the
pair search. Sleep is what takes resting bodies out.

## Limits

- **A constant push stays clamped.** A moving component pressed together every
  tick, by a force and not just by gravity onto a support, hits at time zero
  every tick and does not advance until its velocities agree.
- **A clamped slow body loses its whole interval.** A body of cadence k stopped
  by its component stops for k updates of travel, not one.
- **A clamped faller keeps its velocity.** A body stopped in mid-air by its
  component still gains gravity's velocity for that tick.
- **A solid pushed into a body lifts what stands on that body** through the
  repair, and that lift has no contact record.
- **A lift past a sleeper that no body's path reached** clears it, but neither
  wakes it nor records a contact in that update. The next update holds the pair
  if they still touch.

Not covered: rotation and torque, per-body mass, non-box shapes (see
[`collision-shapes.md`](collision-shapes.md)), joints and other constraints, and
continuous crushing between two solids.
