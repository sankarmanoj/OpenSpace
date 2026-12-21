# LONG ASCENT (working title)

> **Implementation note:** this is an earlier, broader design study and is kept
> for historical context. References below to a DOM or TypeScript interface are
> part of that plan. The shipped Long Ascent interface is now an in-engine C++
> HUD and HUD overlay; see [docs/hud.md](hud.md).

## A cooperative solar-colonization game for the browser

**Game design and technical architecture / working design document**  
Version 0.3 · 15 December 2026 · Status: design draft for discussion  
This revision starts every Program at a ground-side launch base, adds the first orbital-station chapter, and defers time-warp implementation until after the warp-free LEO launch loop.

---

## Executive summary

**Long Ascent** is a persistent, cooperative space-program management game. A group of one to eight players runs a single **Program**—a company, consortium, or agency—from a leased ground-side launch base on Earth to an orbital station, then to permanent settlements on the Moon, Mars, and eventually the asteroid belt.

Players do not assemble rockets part by part. They state what a vehicle must do—payload, required delta-v, engine family, number of stages, reuse, cost ceiling—and the game generates a physically consistent rocket, its mass and cost breakdown, its reliability profile, and its 3D model. The interesting decisions are mission architecture, industrial strategy, finance, timing, and coordination. Orbits are real enough to plan with; aerodynamics and part-level engineering are deliberately out.

Multiplayer is not a mode bolted onto a single-player campaign. The Program is the unit of play and the server is authoritative. Solo play is a Program of one. Every Program has a shared clock, a shared treasury, shared hardware, roles, permissions, and a set of rules for agreeing on time warp. Time itself is a negotiated resource: warping past a maneuver, a contract deadline, or another member's docking approach requires consent and automatically stops for events that need a human decision.

The browser client is C++ compiled to WebAssembly, with WebGPU doing the 3D rendering, visualization, and GPU compute. A shared C++ simulation core runs on both client and native server. The client uses WebAssembly threads for procedural generation, trajectory searches, and other heavy work; the server uses an actor model so many Programs can run concurrently on one machine. The design exploits the browser's strengths—instant access, cloud saves, procedural content, a small download—and hides its costs behind an event-driven simulation, server authority, and a deliberate return to the management screen whenever the clock is not moving.

### The ten-second pitch

> You and your friends inherit a small ground-side launch base, a government grant, and a deadline. Design a rocket by describing what it must lift and how far it must go. Launch a satellite to pay the bills, put a station in orbit, and build it into a place where people can live. Then fly a crew to the Moon, dig ice, make fuel, build a depot, and fuel a Mars expedition from the Moon instead of from Earth. Keep the Program solvent, keep the crew alive, and decide together when to fast-forward.

### Decisions at a glance

| Question | Answer in this design |
| --- | --- |
| What is the unit of multiplayer? | A persistent **Program** shared by up to eight members. Solo is a Program of one. |
| Where does a Program start? | A leased ground-side complex, **Meridian Base**, with a launch pad, integration hangar, mission control, and propellant farm. There is no starting orbital station; the first station must be built and launched. |
| Is there a shared MMO solar system? | No, not at launch. Programs are private, cloud-hosted cooperative campaigns. Cross-Program social features are asynchronous and optional. |
| How does time warp work with friends? | Shared Program clock. The effective warp rate is the lowest rate requested by any connected, non-AFK member. Events stop time automatically. If nobody is connected, time does not advance. |
| How are rockets designed? | Requirements → procedural generator. Payload, delta-v, engine family, stage count, reuse, reliability, and cost constraints are the inputs; geometry, mass, engines, tanks, and price are derived. |
| Is there aerodynamics? | No. Atmospheric bodies use ascent/descent loss parameters and generated landing kits. There are no wings, planes, or atmospheric flight scenes. |
| What is the orbital model? | Patched conics on hierarchical two-body orbits, with an event-driven scheduler and a Lambert-transfer planner. No full n-body simulation. |
| What is the economy? | Grants, venture capital, satellite launches, tourism, cargo and crew services, propellant and commodity sales, local ISRU, and settlement economies. |
| What are the main currencies? | Program funds (M$), research points, reputation, and founder equity. |
| Where is the code? | C++20 simulation and rendering core compiled to WebAssembly; native C++ authoritative server; TypeScript only for the accessible DOM UI shell. |
| What is the launch scope? | Earth orbit, the Moon, Mars, and a first asteroid-belt destination. Outer planets, shared cross-Program markets, and mobile clients are post-launch. |

### What this document is—and is not

This is a **north-star design and implementation document**, not a schedule commitment. It aims to make the game coherent enough to prototype and to make the first major technical risks visible. Numbers marked as examples or starting values are tuning heuristics, not final balance. Where a choice is still open, it is listed in the final section.

The document assumes the browser C++ stack already prototyped in this workspace (Aether Drift): Emscripten, Dawn's `emdawnwebgpu` port, raw WebGPU, embedded WGSL, procedural rendering, and a headless-browser test harness. That prototype contains a useful renderer and toolchain but no persistent simulation, networking, or multiplayer. Part II explains what can be reused and what has to be built.

---

## Contents

**Part I — Game design**

1. The pitch
2. Multiplayer without asterisks
3. Campaign and progression
4. The solar system
5. Core loop and session experience
6. Mission operations
7. Procedural vehicles
8. Stations, settlements, and industry
9. Economy and finance
10. Research, technology, and astronauts
11. Interface, onboarding, and audio
12. Content, balance, and scope

**Part II — Technical architecture**

13. Technical goals and constraints
14. System overview
15. Simulation core
16. Procedural vehicle implementation
17. Multiplayer and networking
18. Threading and concurrency
19. WebGPU rendering
20. Browser client architecture
21. Server implementation and persistence
22. Testing, performance, and operations
23. Implementation roadmap and risks

**Appendices**

A. Glossary  
B. Formula sheet  
C. Data and protocol sketches  
D. Content definition examples  
E. Open design questions

---

# Part I — Game design

## 1. The pitch

### 1.1 High concept

A group of friends runs a space development Program in a near-future solar system. They begin with a small ground-side launch base, a seed grant, and a mandate to reach orbit. By designing launch vehicles and spacecraft from performance specifications rather than parts, they bootstrap an industrial base: first an orbital station, then a lunar station, then Mars, and eventually the asteroid belt. Every vehicle and structure is tangible, survives between sessions, and can be reused, refueled, docked with, and lost.

The fantasy is not "be an astronaut." It is **"run the organization that makes an interplanetary civilization possible—with your friends."** Players are mission directors, chief engineers, and financiers looking at orbital maps and spreadsheets, occasionally taking the controls for a delicate burn or docking. The emotional beat is seeing a rocket generated from a one-page specification become a real, named vehicle that flies a mission you planned—and then seeing the propellant it needs come from a mine you built on the Moon.

### 1.2 Design pillars

1. **The specification is the rocket.**  
   Rocket design is a conversation about requirements and trade-offs, not a puzzle about where to click a decoupler. A player who understands payload, delta-v, thrust-to-weight, staging, and cost should be able to design a good vehicle without knowing what a fuel tank looks like.

2. **Orbits are logistics, and logistics is business.**  
   Orbital mechanics is the map that connects every system. A better transfer, a lighter engine, or a locally produced kilogram of propellant changes what is economically possible. The game should make delta-v visible as a kind of currency.

3. **Time is shared, and warping is a decision.**  
   No one should stare at a coasting spacecraft for eight real-time months. No one should be able to skip past a friend's docking approach. The shared clock and its consent rules are a core mechanic, not a settings menu.

4. **Infrastructure creates income.**  
   Money is not only won from one-off missions. Stations, depots, mines, refineries, labs, shipyards, and settlements create recurring services, reduce future costs, and open new markets. Growth should feel like building an economy, not grinding contracts.

5. **Every failure is a story, never a dead end.**  
   Missions can fail, but the game provides useful warnings, abort modes, rescue options, insurance, and financial restructuring. Randomness creates tension; it must not silently erase hours of work.

6. **Browser-native, without asking players to install anything.**  
   A small download, cloud saves, drop-in play, and high-end procedural 3D via WebGPU. A management UI that is as usable as a desktop application. C++ is used where performance and shared logic matter.

### 1.3 What makes it different

Comparable games ask players to build rockets from parts, fly them manually with realistic aerodynamics, or manage a static factory. Long Ascent occupies a specific gap:

- **Like Kerbal Space Program**, it has real orbital mechanics, delta-v budgets, staging, docking, and a sense of place in the solar system.
- **Unlike KSP**, vehicle design is specification-driven and the simulation layer is optimized for persistent multiplayer and time-warps rather than per-part physics.
- **Like a logistics and management game**, income, infrastructure, and supply chains matter as much as any individual flight.
- **Unlike an MMO**, a Program is a small, private cooperative unit with a shared save and a shared clock. You do not have to schedule your life around a hundred strangers' real-time market.
- **Unlike a browser spreadsheet**, the 3D visualization, procedural vehicles, and hands-on docking give the abstractions a physical presence.

### 1.4 The core novel mechanic: the generated vehicle

Most space games make the player build the rocket. Long Ascent makes the player **write the request for proposals**.

The player selects:

- what the vehicle must carry;
- where it starts and what it must do;
- how much delta-v the mission requires;
- an engine family and propellant;
- the number of stages;
- whether it must be reusable, human-rated, or cheap;
- optional constraints such as diameter, maximum acceleration, or a cost ceiling.

The generator then decides the engine count, tank sizes, structural layout, fairing, landing kit, and geometry. It reports a bill of materials, cost, mass, TWR, stage-by-stage delta-v, reliability, and a 3D model. The design can be iterated in seconds, shared with the Program, manufactured, tested in a free simulation, and eventually built and flown.

The sweet spot is **constraint pleasure**: enough variables to make a trade-off meaningful, not so many that the player feels like an aerospace drafting office. A player might deliberately choose two stages instead of three to save cost, accept a lower TWR and add solid boosters, or pay more for a methalox engine that can be reused and refueled on Mars. These are decisions a mission director can understand.

### 1.5 Non-goals

The following are deliberately excluded. They are not omissions; they are scope protection.

- **Part-level rocket construction.** No placing fuel tanks, struts, decouplers, or engines by hand. There is no part catalog in the KSP sense.
- **Aerodynamics, planes, or spaceplanes.** Atmospheric ascent and entry use generated loss budgets and equipment kits. No wings, lift, drag, or atmospheric flight scene.
- **Full n-body gravity.** The game uses patched conics with hierarchical two-body orbits. Lagrange points and low-energy transfers are out of scope for 1.0.
- **A shared real-time MMO universe.** A Program is an independent cooperative campaign. Large-scale cross-Program competition could be added later without changing the core.
- **Weapons, combat, and piracy.** This is a game about building things. Conflict is commercial, contractual, and occasionally political.
- **Character avatars and EVA.** Players are mission directors, not astronauts. The astronauts are NPC employees with names, skills, and mortality.
- **Terraforming or full city simulation.** Settlements have capacity, production, population, and autonomy statistics; they are not simulated street by street.
- **Light-time communication delays.** Command and control are abstracted. The multiplayer network's latency is not explained away as radio lag.
- **Pay-to-win or idle timers.** No currency can be bought, and nothing progresses while a player is offline. Premium purchase or subscription buys content, not advantage.

### 1.6 Audience, platform, and session shape

**Audience:** players who enjoy Kerbal Space Program's planning and spectacle but not necessarily its manual part assembly; fans of management games such as Factorio, Oxygen Not Included, and Transport Tycoon; groups who want a cooperative campaign that respects their schedules.

**Platform:** desktop web browsers with WebGPU. A keyboard and mouse are the primary input; gamepads are supported for flight. A touch-friendly management-only interface and mobile support are post-launch possibilities. The game should run acceptably on recent integrated GPUs at reduced quality.

**Session shape:** 30–120 minutes, with the ability to drop in and out. A long mission may span many sessions because Program time pauses when everyone leaves. Progress is not wall-clock-gated.

**Business model:** buy-to-play or a modest subscription for hosted Programs, with cosmetic livery and campaign packs as optional extras. No randomized monetization. Hosting costs are kept down by the fact that a Program consumes CPU only while members are online.

### 1.7 The player's first hour

A new Program begins on 1 January 2035 with:

- a leased ground-side launch complex called **Meridian Base** at Cape Meridian, with a pad, integration hangar, mission control, tracking, and a small propellant farm;
- M$ 35 in cash;
- a **Meridian Development Grant** worth M$ 80 in milestone payments;
- a small set of first-generation technologies;
- two to eight players, one of whom is the Program Director.

The first chapter is a ground-to-orbit story. The player starts with a pad and a hangar, not a station. The opening tasks are to design a small rocket, complete a commercial satellite launch, fly a crew to orbit, and place the first station core in low Earth orbit. Once the core is up, the Program can turn it into a working station: add life support, habitation, power, and a laboratory; host a tourist; and start using orbital propellant. The first crewed lunar mission and the first lunar station follow, then Mars and the belt.

This starting state is important for pacing. The player gets a tangible place to operate and upgrade immediately—but it is on Earth, so the first rocket and the first orbital station are achievements rather than gifts. The ground base also gives Chapter I its own physical identity: a launch campaign run from a real pad, with limited vehicle size and a cash balance that makes the first commercial launch matter.

---

## 2. Multiplayer without asterisks

### 2.1 The Program is the unit of play

A **Program** is a persistent shared campaign. It contains:

- a treasury, revenue, debt, and an equity cap table;
- a fleet of vehicles, stations, bases, and cargo;
- a roster of NPC astronauts and staff;
- a research state and a technology tree;
- contracts, grant milestones, and market inventory;
- a shared mission log and calendar;
- a set of members with roles and permissions;
- one canonical Program time.

The server that hosts a Program is authoritative for all of it. A Program can be private, joinable by invitation code, or (later) listed in a limited directory. Programs belong to their members; there is no player-owned property inside a Program. That single rule prevents most ownership conflicts: every vehicle is a Program asset, every dollar is Program money, and every member can be granted or denied the ability to spend or fly.

Solo play uses exactly the same Program structure with one member. There is no separate single-player simulation path, which means a solo player exercises the same time-warp state machine, networking protocol, and persistence code as a group.

### 2.2 Why not one shared MMO solar system?

The obvious alternative is a single persistent universe with many Programs and one shared physical space. It is tempting, but it conflicts with the core fantasy:

- **Time warp and shared space are incompatible at the scale of the solar system.** Different groups want to fast-forward years to a Mars window at different real-world times. A common clock either forces real-time months-long transfers or turns time control into a global vote among strangers.
- **Interaction boundaries become massive.** Collision, docking, salvage, and market enforcement between thousands of Programs create technical and moderation burdens that do not make the cooperative loop better.
- **The economy becomes a PvP game.** Players who want to build a Moon base with friends should not be forced to compete for launch windows with professional traders.
- **The best stories are local.** "Our Program missed the window because we spent the money on a tourist hotel" is more interesting than "a stranger's tanker undercut our price."

A Program is still persistent, cloud-saved, and multiplayer. Cross-Program features are asynchronous: shareable flight reports, blueprint codes, opt-in leaderboards, and public challenges. A later expansion could add a **Commons**—an asynchronous market or contract board between Programs—but it should not be required for the core game.

### 2.3 Membership, roles, and authority

A Program supports up to eight members at launch. A member has an account, a display name, a color, and present/away status. Members hold persistent permissions and may also take temporary flight roles.

**Persistent permission groups**

| Role | Capabilities |
| --- | --- |
| **Program Director** | Manage members and roles, rename the Program and its livery, set spending approval rules, sign grants and venture rounds, take final decisions on insolvency. At least one member must hold this role. |
| **Flight Director** | Plan and commit missions, approve launches, manage flight rooms, resolve attention events, reassign flight seats. |
| **Pilot** | Take a pilot seat and control a vehicle during an active flight. |
| **Engineer** | Transfer resources, manage ISRU and life support, begin repairs, configure docked stacks, control docking target consent. |
| **Scientist** | Assign research, select science projects and survey priorities. |
| **Financier** | Accept contracts, set prices, issue invoices and payments within approval limits, manage market orders. |
| **Observer** | Read-only access to state and flight; can use chat without affecting the Program. |

These are permission templates, not fixed character classes. A member can hold any combination, and the Program Director can create custom roles. By default, a new Program gives all founding members every permission except member removal and Program deletion; groups can tighten this as they grow. A small group should not need to read a manual about committee procedure before launching a rocket.

**Temporary flight roles** are assigned for a specific mission:

- **Pilot in command**: has the control stick.
- **Systems engineer**: manages docking, fuel transfer, power, and repairs from the mission-control panel.
- **Flight director**: resolves go/no-go decisions and can hand off control.
- **Observer**: watches and can annotate the mission log.

Control transfer is explicit: a pilot requests or is granted a seat, the previous pilot sees the change, and the server records it. There is never a race between two players fighting over the same stick.

**Spending approvals.** The Director can set a threshold in M$ above which a purchase, contract acceptance, or launch commitment requires a second member's approval. Below the threshold, anyone with the relevant role can act. The approval request appears in chat and the dashboard; it expires after a configurable time or can be revoked. This is optional and off for groups that prefer speed.

### 2.4 Shared ownership, shared consequences

Everything in a Program is shared:

- Blueprints are visible to all members and can be forked.
- The treasury is one account. There are no personal wallets.
- Vehicles, stations, and cargo are Program assets. A member can be assigned as the custodian of an asset, but custody is a label for notifications and control, not ownership.
- Contracts, grants, and loans are obligations of the Program.
- Reputation and research are Program-wide.
- The final score is a Program score, with founder equity reducing it if the Program sold too much of itself to investors.

This simplification is what makes drop-in cooperation possible. A member who joins on a Saturday can be handed a spacecraft without a trade window, a legal contract, or a trust exercise.

### 2.5 The co-op time contract

Program time only advances while at least one member is connected. If the last member disconnects, the clock stops. This is the single most important rule for making the game fit around a group's life: you cannot lose a mission because you went to work. The server saves the state at the last processed event and can unload the Program when nobody is online.

While at least one member is connected, each connected member has a **time intent**:

- `pause`;
- a warp rate (1×, 10×, 100×, 1,000×, 10,000×, or 100,000×);
- `warp to next event` (a request to jump to the next decision point);
- `away` (not voting; do not show me prompts).

The effective warp rate is the **minimum** rate among connected members who are not away. Any one member can pause the Program. This gives every participant veto power over time, intentionally. If a member is at the controls of a docking approach, their rate is 1× while they are flying, so nobody can fast-forward past them. If they want to skip a long transfer, they raise their rate and the group agrees by doing the same.

If everyone connected is away, the clock pauses until someone returns. Away status is a way to stop blocking the group while stepping away, not a way to keep time running unattended.

A new member who joins an existing Program starts at 1×. The server announces "Warp lowered because X joined" and will not accelerate again until the new member chooses a higher rate or marks themselves away. This avoids dumping a friend into a fast-forwarded orbital maneuver before they know where they are.

`Warp to next event` works differently: it is a request to skip directly to the next decision point. If every non-away connected member requests it, the server may jump immediately. If only some request it, their request acts as the highest warp setting for the normal minimum-rate rule, so it never blocks another member's lower rate. This is a convenience for the common case where everyone is waiting for the same burn.

### 2.6 Warp safety: attention events

Warps never simply run until the requested target time and hope for the best. The server maintains an agenda of events and calculates the next **attention horizon**. When the clock approaches a point at which a human decision is needed, it reduces the warp and stops at a safe lead time.

| Event | Typical lead time | Contingency if no accountable member is available at the gate |
| --- | --- | --- |
| A planned orbital burn | 60 seconds of game time | Execute the planned burn if it was pre-authorized; otherwise coast and stop. |
| A maneuver that changes orbit into a body's SOI | 10 minutes | Do not execute the final burn; remain on the safe coast arc. |
| Docking approach or undocking | 5 minutes | Hold at the approach point; auto-abort to station-keeping if the pilot is away. |
| Landing or surface ascent | 10 minutes | Hold in orbit; do not commit to descent. |
| Engine ignition with manual throttle | at ignition | Ignite only if the burn was armed; otherwise hold. |
| Critical failure | immediate | Enter safe mode, stop the clock, and wait for an authorized member unless a pre-set emergency procedure exists. |
| Life support or power reserve below threshold | 1 game day (or sooner) | Activate reserves; if still unresolved, autopilot to abort toward the nearest safe site. |
| Contract/payment milestone due | 1 game day | Do not auto-accept irreversible obligations; notify the Program. |
| Crewed mission reaching a decision point | 10 minutes or more | Hold and wait for an authorized member if online; otherwise execute the pre-declared contingency. |

An event has a **command policy** set by the member who planned it:

- **Auto**: the server executes the planned action without stopping. This is appropriate for routine cargo burns and automated station-keeping.
- **Review**: the clock stops so a member can confirm, adjust, or cancel.
- **Hold**: the clock stops and the vehicle holds its current state until a member acts.

The default for uncrewed cargo missions is Auto; the default for crewed critical maneuvers is Review. A member may change the policy per event. The interface shows a small badge on every planned burn so there is no ambiguity about what will happen when the Program is not looking.

Mechanically, the lead-time point of a Review or Hold event is a **decision gate**: the clock stops there and does not pass until the gate is resolved. Pre-declared contingencies are part of the mission plan. If the accountable member—or a delegate with an appropriate role—is online and not away when the gate opens, the gate waits for their decision. If nobody with authority is available at that moment, the pre-declared contingency resolves the gate immediately. A member who is away is not shown the prompt and does not block time. An event that no online member is permitted to resolve and whose policy is Hold with no contingency keeps the Program paused until an authorized member returns or another member is granted permission; the UI explains exactly who is blocking and why. This is a deliberate safety feature, not a bug.

### 2.7 What happens during warp

The simulation does not integrate every vehicle at 60 Hz while the clock is at 100,000×. Most of the Program is event-driven:

- coasting vehicles follow analytic trajectories;
- the next maneuver, SOI crossing, arrival, resource threshold, or deadline is a scheduled event;
- production, research, life support, finance, and market prices are advanced in coarse game-time steps (typically per day, with event boundaries inserted);
- the server processes events in chronological order and stops at the first event that requires attention.

The client does not need to receive a state update every simulated tick. While warping, it displays the orbital map and a locally predicted trajectory based on the last authoritative statement. When the warp stops, the server sends a fresh authoritative snapshot. The server remains the only authority on outcomes.

This is why the co-op time model is implementable: a Program with fifty coasting missions does not cost fifty physics simulations. It costs an event queue and a handful of orbital propagations.

### 2.8 Joining, leaving, and reconnecting

- **Joining mid-flight** pauses the Program at the next safe moment (usually immediately) and resets the effective warp to 1× until the new member sets an intent. They receive a full snapshot of the Program and a short "what is happening now" briefing.
- **Leaving** releases any control seats, removes their time intent after a short grace period, and starts a safe hold if they were actively piloting. The Program does not stop forever because someone's browser crashed.
- **Disconnecting during a critical phase** triggers the same safe-hold or auto-abort contingency that applies to an away member. When they return, they see the event log and can resume.
- **Server restarts** restore the Program from the latest snapshot and event journal. Clients reconnect and are resynchronized; no client-side state is trusted.
- **No one online** means the Program is saved and unloaded. There is no offline progression, no decaying orbits, and no missed deadlines caused by real life.

Chat, presence, and a persistent mission log make it easy for members who were absent to catch up. The flight log is written in plain language ("Maya committed the TLI burn; the burn executed automatically") rather than only as raw simulation events.

### 2.9 Multiple activities at once

Members can do different things at the same Program time:

- one member is designing a rover in the Design Bureau;
- one is negotiating a grant;
- one is flying a crew rotation to the orbital station;
- one is managing a robotic lunar landing.

There may be several active flights at once. A **flight room** is a real-time simulation context for a vehicle that needs manual control (a docking approach, a landing, or a manual burn). An active flight room caps the effective warp rate at 1× until the pilot releases it. Other members can continue planning or managing production while that happens.

If two members want to manually fly two separate missions at the same time, they can: the Program clock runs at 1× and both flight rooms advance together. This is the main reason the game needs an authoritative 60 Hz tick for active flight rooms while the strategic layer remains event-driven.

### 2.10 Social design

Multiplayer is not only synchronization. The social layer should make cooperation pleasant:

- **Presence and time-intent indicators** show who is online, who is flying, and who is holding up warp.
- **Pings and markers** let a member point at a vehicle, port, burn, or resource and say "look here."
- **Shared blueprints and revision history** allow better designs to spread.
- **Mission proposals** let a member draft a mission and cost estimate for approval, rather than spending the treasury unilaterally.
- **Mission log and shared calendar** record decisions, upcoming windows, and deadlines.
- **Text chat** with channels for Program-wide and mission-specific conversation. Optional voice chat via a browser voice provider, integrated in a later milestone, must have a persistent mute/deafen control and an obvious indicator.
- **Flight reports** can be exported as an image and a short URL, with permission. Only state the Program chooses to share leaves the server.

The Program Director can remove a member, transfer the Director role (there must always be at least one), and regenerate invite codes. Abuse and reporting tools are part of the service, not an afterthought.

---

## 3. Campaign and progression

### 3.1 The starting state: Meridian Base

Every new Program begins with the same narrative setup, but not the same choices:

- **Date:** 1 January 2035.
- **Starting cash:** M$ 35.
- **Leased asset:** Meridian Base, a compact ground-side launch complex at the fictional **Cape Meridian**. It includes one medium-lift pad, an integration hangar, a small mission-control center, a tracking dish, and a basic propellant farm. The lease costs M$ 0.4 per game month and can be bought out later. Pad, hangar, and range upgrades are available.
- **Grant:** the **Meridian Development Grant**, a milestone-based award with an M$ 80 ceiling. It pays an immediate mobilization tranche of M$ 20 and further tranches for the first orbital launch, the first commercial satellite delivery, the first crewed orbital flight, and placing the first station core in LEO.
- **Launch access:** the base's pad and range agreement, with a per-launch range fee. The initial pad can handle small-to-medium vehicles; a larger-diameter pad and a heavy-lift pad are upgrades.
- **Technology:** first-generation kerolox and methalox chemical engines, standard docking ports, basic solar power, open-loop life support, basic capsules and cargo carriers, and basic orbital habitats.
- **Advisors:** a tutorial/mentor layer that explains orbital mechanics, delta-v, the generator, and the economy without taking control.

The Program's founding is intentionally modest. The base exists, but no hardware is in orbit yet; the first space asset must be designed, financed, and launched. This directly delivers the promised progression: a ground base first, then an orbital station, then a lunar station, then Mars.

The opening budget is deliberately cash-tight. Most groups will need an early satellite contract, a seed round, or a short loan to bridge the first rockets and base upgrades; the grant pays for outcomes, not for the working capital to reach them. This makes the first chapter about choosing a financing path as well as choosing a rocket.

### 3.2 The campaign arc

The campaign has five chapters plus an endgame objective. Chapters are not rigid linear levels. If a wealthy Program wants to send a robotic probe to Mars while still running its LEO tourism business, it can—the technology and financing simply have to be there. Chapters describe the intended order of capability and provide narrative and financial structure.

| Chapter | Intended focus | Representative objectives | New systems foregrounded |
| --- | --- | --- | --- |
| **I. Meridian Base** | Earth surface and launch | Use Meridian Base's pad and hangar; design and launch the Program's first orbital rocket; complete a commercial satellite launch contract; fly two crew to LEO and back; place the first station core in orbit. | Vehicle generator, launch/ascent, orbital map, satellite contracts, founding grants, base operations, basic finance ledger. |
| **II. Meridian Station** | Low Earth orbit | Outfit the station core with life support, habitation, power, and a laboratory; complete a 30-day crewed occupancy; host a paying tourist; launch three commercial satellites; establish a small propellant depot; achieve a positive quarterly cash flow. | Docking, station operations, tourism, station grants, orbital refueling, finance and venture capital. |
| **III. The Lunar Shore** | Cislunar space and the Moon | Survey lunar ice; land a robotic prospecting mission; complete a crewed lunar flyby or orbit; establish a polar lunar station with ISRU; demonstrate in-space refueling from lunar propellant. | Cryogenic propellant handling, ISRU, long-duration life support, advanced docking, lunar landing/ascent, larger launch vehicles. |
| **IV. The Long Crossing** | Mars | Pre-position uncrewed cargo; establish a Mars orbit station or Mars surface base; produce ascent propellant on Mars; land a crew; return them safely; establish a recurring Mars logistics service. | Transfer windows, long-duration crewed missions, radiation and medical systems, Mars EDL kits, larger financial structures, long-term colonies. |
| **V. The Belt** | Main-belt bodies and outer economy | Prospect and mine asteroids; establish a Ceres hub; demonstrate closed-loop settlement autonomy; build export industries; complete the Solar Charter. | Low-thrust/hybrid propulsion, large-scale in-space construction, advanced automation, autonomous settlements, perhaps nuclear power. |
| **Solar Charter** | Endgame | Three off-Earth settlements on different bodies reach high autonomy and the Program has a permanent off-Earth population. | Score, legacy report, continued sandbox play. |

The early campaign should be completable without a guide. Each chapter opens with one or two concrete goals, then offers contracts that teach the next system. Mid-campaign, the player is choosing among opportunities rather than following a quest marker.

### 3.3 Access, gates, and milestones

The game avoids hard "you may not go to Mars until chapter IV" walls. Instead, the world makes the first step in each direction expensive and visible:

- Contracts and grants for a region appear when the Program has demonstrated the relevant capability and has enough reputation.
- Some technologies are only useful after a first mission (for example, Mars ISRU requires samples and operations data from a robotic precursor).
- The first crewed Mars grant is not available until a Mars surface sample-return or equivalent robotic demonstration has succeeded.
- Missions to a new body have unknown environmental parameters until surveyed. This is a discovery mechanic, not a blindfold: launch windows and coarse data are known, but exact site conditions, ice concentration, and hazard levels are revealed by orbiters and rovers.

Players can attempt a crewed Mars mission early if they can build a reliable enough vehicle and afford the life support. It will probably be a bad idea, and the game will show them why in the mission planner. That is more interesting than a locked button.

### 3.4 The Colonization Index

The campaign is ultimately about colonization, not just flags and footprints. Progress is measured by a **Colonization Index** made of per-settlement autonomy and permanent population.

Each settlement has an **Autonomy score** from 0 to 100:

| Component | Weight | What raises it |
| --- | --- | --- |
| Life support closure | 20% | Local oxygen and water recycling and production meet consumption. |
| Food self-sufficiency | 15% | Greenhouses and local food production cover most calories. |
| Propellant self-sufficiency | 15% | Local ISRU produces the propellant the settlement and its traffic consume. |
| Power resilience | 15% | Local generation meets baseload and reserve requirements, with storage and repair capability. |
| Manufacturing and maintenance | 15% | Local workshops produce spares and structural material; settlements can repair rather than wait for Earth. |
| Health and habitation | 10% | Medical facilities, radiation protection, exercise, and morale are adequate for permanent residents. |
| Local economic base | 10% | Local services and exports cover local operating costs without perpetual Earth grants. |

The **Colonization Index** is a weighted sum across settlements, counting population and autonomy, with a bonus for settlement diversity (different bodies and different industries). The exact formula is a balance knob.

The **Solar Charter** endgame triggers when:

- at least three off-Earth settlements on different bodies have an Autonomy score of 75 or higher;
- the Program has at least 300 permanent off-Earth residents;
- no settlement depends on an emergency Earth resupply to meet life support;
- the Program has completed a crewed Mars return and at least one asteroid-surface operation.

These thresholds are placeholders to be tuned in simulation. The point is to make "colonize the solar system" concrete: people living somewhere, making what they need, and not requiring a new grant every year to survive. After the Charter, the Program can continue in an endless mode.

### 3.5 Modes and difficulty

Every Program is created with a mode and a set of difficulty switches. These can be changed only before the first mission, except in sandbox.

| Mode | Description |
| --- | --- |
| **Campaign** | The default. Persistent, no save-scumming, random failure enabled, economy and reputation matter. |
| **Assisted** | Same campaign, but with stronger autopilot, generous abort windows, lower failure severity, and an emergency loan option. Intended for players new to orbital mechanics. |
| **Sandbox** | Unlimited funds, all technologies available, failures optional, no persistent score. Still multiplayer and still uses the same Program server. Used for teaching, testing, and creative play. |
| **Simulation** | A zero-consequence trial of a specific vehicle and mission using the same simulation code. No money is spent, no Program time passes, and random catastrophic failures are disabled. Available from the Design Bureau and Mission Planner in all modes. |

Difficulty is granular rather than a single slider:

- orbital autopilot availability (SAS modes, automatic burn execution, docking computer);
- failure frequency and severity;
- economic difficulty (contract margins, grant generosity, interest rates);
- time limits for attention events;
- whether crew deaths are possible;
- whether the game allows rewind-to-checkpoint (default off in campaign).

The Assisted mode must still be the real game, not a tour. A player who uses every assist can complete missions, but they still make the financial and mission-architecture decisions.

### 3.6 Failure, recovery, and finality

A space program is a story of setbacks. Long Ascent should have enough failure to create tension, but it must be fair:

- **Warnings before consequences.** Reliability estimates, resource forecasts, life-support margins, and abort feasibility are shown before launch. A reserve can be set as an explicit number of days of life support, delta-v, or money.
- **Failures are designed, not arbitrary.** Every failure has a cause shown in the UI, an effect on current capability, and at least one possible response if the crew is alive. Players can abort, switch to a backup engine, skip a burn, sacrifice the payload, or dispatch a rescue.
- **No invisible randomness.** A failure roll happens at a narratively visible checkpoint (engine ignition, staging, a major burn, a docking capture, a long-duration medical check), not silently mid-coast. Outcomes are logged.
- **Recovery is gameplay.** Rescuing a stranded crew, recovering a booster, salvaging a payload, and renegotiating a missed contract are mission types.
- **Financial failure is a process.** If cash drops below zero, the Program enters financial distress: it can sell assets, seek a bridge loan, raise a down round, or sell a facility. If it still cannot meet obligations, the Program is dissolved and the player may start a new one in the same group. There is no sudden game over hidden behind an accounting error.
- **No save scumming in Campaign.** The Simulation mode exists so that players can test a mission without risk. The server's random outcomes are not reproducible by a client.

Failure severity is a difficulty setting. Even at low severity, a failed landing can strand a crew until rescue; it should not delete the Program's progress silently.

---

## 4. The solar system

### 4.1 Fidelity and scale

The game uses real physical parameters and real-ish distances, but not every physical effect:

- **Included:** Newtonian two-body gravity within a body's sphere of influence; patched-conic transitions between parent and child bodies; real orbital radii, eccentricities, inclinations, radii, masses, rotation periods, and surface gravities; transfer windows; hyperbolic arrival and departure; plane changes; propellant mass ratios; staging.
- **Abstracted:** atmospheric drag, lift, heating, structural vibration, finite engine transients, fluid slosh, solar radiation pressure, third-body perturbations inside an SOI, J2 and other non-spherical gravity, light-time, and communications coverage.
- **Ignored:** relativity, n-body chaos, Lagrange points, low-energy transfers, gravitational radiation, and anything below the vehicle's component level.

The sun, planets, and major moons follow Keplerian orbits. The game starts in 2035 and uses an ephemeris calculated from real orbital elements at an epoch; the exact positions don't need to match JPL to the arcsecond for a management game, but the synodic periods—the timing of Earth–Mars windows—should be correct. The server owns the universe definition; clients receive it from the server. This avoids the "desync" that would occur if both ends computed ephemerides slightly differently.

Distances are true in physics. The orbital map may compress them visually for readability, but the labels and transfer calculations use true values. A 384,400 km Earth–Moon distance is still 384,400 km when the Lambert solver runs.

### 4.2 Bodies

These are the bodies needed for the launch and campaign scope. Values are real-world approximate values for design reference; the server's data file is authoritative in-game.

| Body | Parent | μ (km³/s²) | Mean radius (km) | SOI radius (km) | Surface gravity (m/s²) | Rotation period | Atmosphere | Gameplay role |
| --- | --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| **Sun** | — | 132,712,440,018 | 696,340 | — | 274.0 | 25.4 d | — | Central body and energy source |
| **Earth** | Sun | 398,600.44 | 6,371.0 | 924,600 | 9.80665 | 23.934 h | 1 atm | Home market, launch site, talent, finance |
| **Moon** | Earth | 4,902.8 | 1,737.4 | 66,200 | 1.625 | 27.32 d (locked) | None | First off-world resource economy |
| **Mars** | Sun | 42,828.4 | 3,389.5 | 577,200 | 3.71 | 24.623 h | ~0.006 atm | Second settlement target and a transfer-window puzzle |
| **Ceres** | Sun | 62.63 | 469.7 | 77,000 | 0.28 | 9.07 h | None | Belt hub, volatile depot |
| **Vesta** | Sun | 17.29 | 262.7 | 39,000 | 0.25 | 5.34 h | None | Belt mining and construction target |
| **Phobos** | Mars | 0.000711 | 11.3 | special* | 0.0056 | 7.65 h | None | Mars-orbit staging and low-gravity outpost |
| **Deimos** | Mars | 0.000096 | 6.2 | special* | 0.003 | 30.3 h | None | Secondary Mars rendezvous target |
| **Jupiter** | Sun | 126,686,534 | 69,911 | 48,200,000 | 24.79 | 9.925 h | Gas giant | Post-launch outer system |
| **Europa** | Jupiter | 3,202.7 | 1,560.8 | 9,700 | 1.315 | 3.55 d (locked) | Thin | Post-launch science target |
| **Ganymede** | Jupiter | 9,887.8 | 2,634.1 | 24,400 | 1.428 | 7.15 d (locked) | Thin | Post-launch settlement target |
| **Saturn** | Sun | 37,931,207 | 58,232 | 54,500,000 | 10.44 | 10.56 h | Gas giant | Post-launch outer system |
| **Titan** | Saturn | 8,978.2 | 2,574.7 | 43,300 | 1.352 | 15.95 d (locked) | 1.45 atm | Post-launch chemistry and settlement target |
| **Enceladus** | Saturn | 7.2027 | 252.1 | 490 | 0.113 | 1.37 d (locked) | None (plume) | Post-launch science and volatiles |

SOI radii are approximate and are computed for this table from the patched-conic approximation \(r_{SOI} \approx a(m/M)^{2/5}\); they establish scale only. The game stores its own computed values. *Phobos and Deimos are marked special: their nominal SOI radii are at or near their own surfaces (Phobos's is inside its radius), so they are modeled as microgravity surface sites inside Mars's SOI rather than as independent patched-conic spheres. The outer-system rows are included so that the universe model is not Earth–Moon-only, but they are not launch scope.

### 4.3 Sites and resources

Landings happen at named **sites** rather than anywhere on a sphere. Each site has a latitude, longitude, terrain archetype, environment, and surveyed properties. New sites are revealed by orbiters, rovers, and crewed reconnaissance.

| Site | Body | Why it matters |
| --- | --- | --- |
| **Cape Meridian** | Earth | Starting ground base: medium-lift pad, integration hangar, mission control, tracking, propellant farm, range fees; upgradeable. |
| **Shackleton Rim** | Moon, south pole | Long sunlit periods, nearby permanently shadowed ice deposits; the classic first lunar base. |
| **Malapert** | Moon, south pole region | Alternative polar site with different access and communications geometry. |
| **Mare Tranquillitatis** | Moon, equatorial | Easier landing/access, lower ice concentration; legacy and tourism value. |
| **Phoenix Landing Site** | Mars, northern plains | Shallow ice and flat terrain; good for ISRU and large bases. |
| **Jezero-like Fan** | Mars, equatorial | Ancient delta with science value and accessible, level terrain. |
| **Arcadia Planitia** | Mars, mid-latitude | Ice-rich, moderate slopes, strong candidate for agriculture and propellant. |
| **Occator** | Ceres | Bright salt deposits, water and volatile access; belt hub. |
| **Vesta Rhea–Silvia** | Vesta | Metal-rich and impact-excavated, low gravity; construction testbed. |
| **Phobos Station** | Phobos | Very low-gravity staging depot for Mars operations. |

Exact sites and their resources are content and can expand. For launch scope, Earth orbit, the Moon, Mars, and the Ceres/Vesta belt have enough sites to make the strategic map interesting without requiring a procedural surface geologist.

### 4.4 Reference delta-v budgets

For players and designers, delta-v is the map's unit of distance. The in-game planner computes exact values for the selected dates and orbits. The table below is a set of approximate planning values at the level of "enough to know whether this architecture is plausible," not a replacement for the solver.

| Leg | Approximate delta-v (km/s) | Notes |
| --- | ---: | --- |
| Earth surface → 200 km LEO | 9.3–9.5 | Includes gravity and ascent losses; equator-eastward launch is best. |
| LEO → lunar transfer (TLI) | 3.1–3.2 | From a 200 km LEO; more for high-energy trajectories. |
| Lunar orbit insertion from transfer | 0.8–0.9 | Into a low lunar orbit; depends on arrival geometry. |
| Moon surface → low lunar orbit | 1.7–1.8 | Airless ascent. |
| Low lunar orbit → Moon surface | 1.9–2.0 | Powered descent. |
| LEO → Mars transfer (TMI) | 3.5–3.9 | Minimum-energy window; varies substantially with date. |
| Mars orbit insertion from transfer | 1.5–2.1 | Aerocapture can reduce this to nearly zero with an EDL kit. |
| Mars surface → low Mars orbit | 3.8–4.2 | Airless-style ascent with Mars gravity losses included. |
| Low Mars orbit → Mars surface | 3.6–4.0 pure propulsive; as low as ~1.5–2.0 with an EDL kit | Heat shield, parachute/ballistic entry, and retrorocket kit. |
| LEO → low Mars orbit (chemical, no aerocapture) | 5.1–6.0 | TMI plus MOI. |
| Earth surface → lunar surface (via LEO) | ~15.0–16.0 | Launch, TLI, LOI, descent, with little margin. |
| Moon surface → Earth surface | ~2.7–3.0 to Earth arrival | Ascent + TEI; Earth EDL is handled separately. |

The huge difference between a kilogram launched from Earth and a kilogram produced on the Moon is the central economic fact of the game. A lunar propellant plant does not need to be cheaper than Earth production in absolute terms; it needs to be cheaper than launching that propellant through Earth's gravity well and then transporting it to where it is consumed.

### 4.5 Travel times and windows

The game uses time compression, not faster spacecraft:

- Earth–Moon transfers take roughly 3–5 game days.
- Earth–Mars minimum-energy transfers take roughly 6–9 game months.
- Mars launch windows occur roughly every 26 months because of the synodic period of Earth and Mars.
- Outer-planet transfers take years; that is post-launch content.

The mission planner presents a **transfer window search**: choose a departure date range and an arrival date range, then solve Lambert's problem across a grid. The result is a porkchop plot of departure delta-v, arrival delta-v, and time of flight. The player can select a minimum-energy solution, a faster solution, or a fixed arrival date. The planner adds up the complete mission delta-v with the launch/ascent/descent legs and checks TWR, life support, and power.

Travel time matters because it consumes life support, crew health, propellant boiloff, and sometimes patience. It also creates the main strategic rhythm: you plan for months of game time, then the Mars window opens.

### 4.6 What is deliberately not simulated: light-time

In reality, commanding a Mars spacecraft from Earth involves minutes to tens of minutes of light-time delay. Simulating that would multiply the ways a co-op group can fail and would make "mission control" mean something different for every body. Long Ascent instead treats command as a gameplay abstraction: local flight computers execute high-level plans, and player intervention is a management interface, not a literal radio signal. Engineers can call this a simplification; it is a deliberate one. The game's challenge is architecture and coordination, not anticipation of seconds of propagation delay.

---

## 5. Core loop and session experience

### 5.1 The strategic loop

On the management screen the repeated loop is:

1. **Find money.** Read contracts, grant opportunities, market prices, and investor interest.
2. **Choose a goal.** Raise reputation, prove a technology, reach a new body, solve a supply bottleneck, or improve autonomy.
3. **Specify a vehicle or facility.** Use the Design Bureau or settlement planner to turn requirements into a build order.
4. **Finance and build.** Commit funds, schedule manufacturing and launch slots, and wait for delivery.
5. **Plan and fly the mission.** Use the transfer planner, choose a flight profile, and check resources.
6. **Operate infrastructure.** Dock, transfer propellant, deploy payloads, start ISRU, host tourists, and service stations.
7. **Get paid and reinvest.** Collect payments, retire debt, buy technology, and expand.

The loop is intentionally not "launch more rockets." A great Program eventually makes more money from assets already in place than from new launches.

### 5.2 The mission loop

Every mission, from a tiny satellite launch to a crewed Mars expedition, follows a common sequence:

1. **Objective and manifest.** Choose the contract, payload, crew, and destination.
2. **Architecture.** Decide whether to use one launch or several, a transfer stage or a separate tug, an EDL kit, a reusable or expendable vehicle, and whether to refuel in orbit or at the Moon.
3. **Design.** Generate or select blueprints, or let the integrated mission autodesigner propose a stack. The simulation mode can test it without consequences.
4. **Plan.** Select a launch window, trajectory, orbit insertion, and landing site. Review delta-v, TWR, life support, power, cost, and reliability.
5. **Commit.** The Program spends money; hardware enters the build queue; launch slots are reserved.
6. **Launch.** Watch or skip the generated ascent. Handle any launch failures with abort/recovery options.
7. **Cruise.** Warp to the next event. The clock normally stops for any maneuver or decision that has a Review policy.
8. **Operate.** Execute burns, dock, transfer propellant, deploy the payload, land, ascend, or return.
9. **Report.** Receive payment, adjust reputation, unlock data or technology, and record the mission in the log.
10. **Learn.** Update the blueprint, buy a better engine, or start planning the next mission.

### 5.3 A session rhythm

A good 90-minute co-op session might look like this:

- **0–10 min — review and planning.** The group logs in, reads the dashboard, and argues about whether to accept a lunar cargo contract or save for a Mars window. The Director approves a new engine test.
- **10–25 min — design and build.** Two members iterate on a two-stage lunar lander while another checks whether the existing tanker can deliver its propellant. The new design is tested in Simulation mode and ordered.
- **25–45 min — launch and cruise.** The launch is committed. The generated rocket rolls out in a short cinematic. Once in LEO, the transfer burn is armed and the group warps to the lunar arrival point.
- **45–65 min — hands-on flying.** A crewed lander descends toward Shackleton; one member flies the final approach while another calls out altitude, propellant, and TWR. The clock is at 1×. The landing succeeds; they mark the site and start deploying ISRU.
- **65–80 min — management.** While the lander is on the surface, another member docks a tanker to the station and begins a cryogenic transfer. Someone else reviews grant milestones. The group warps to the next event.
- **80–90 min — wrap-up.** They assign research, set the next session's goal, and log off. Program time stops when the last member leaves.

The point of this rhythm is variety: no single activity—design, flight, or management—should dominate every session.

### 5.4 The tensions that make decisions interesting

Long Ascent relies on a small number of durable tensions rather than endless new systems:

| Tension | The trade-off |
| --- | --- |
| **Expendable vs. reusable** | Cheap rockets now and more frequent launches, versus expensive hardware and recovery systems that reduce cost per kilogram later. |
| **Earth propellant vs. local propellant** | Earth launch capacity is simple but expensive; lunar or Mars ISRU lowers recurring cost but needs capital, power, and time. |
| **Integrated vehicle vs. orbital assembly** | A single big rocket is simpler to plan; distributed launches, docking, and refueling create flexibility and reuse. |
| **Robotic vs. crewed** | Robots are cheaper and safer but slower and less capable; crew build reputation, do research, and unlock contracts, but need life support and carry risk. |
| **Grants vs. venture capital vs. revenue** | Grants are non-dilutive but slow and conditional; VC is fast but dilutes the founders and imposes milestones; revenue is self-funded but scarce at the frontier. |
| **Cost vs. reliability** | Cutting margins and using new technology improves the near-term balance sheet; failures cost more. |
| **Reliability vs. performance** | Advanced engines and aggressive mass fractions improve capability but add uncertainty. |
| **Manual control vs. automation** | Autopilot is safer and easier, but may be less efficient and can fail; manual flight is rewarding but skill- and latency-dependent. |
| **Depth vs. breadth** | Going deeper on one body (autonomy, industry) versus planting flags across more bodies for contracts. |
| **Founder independence vs. growth capital** | The success score rewards both capability and ownership; investors can accelerate the former at the cost of the latter. |

Every new system should add a decision to one of these tensions—not just another bar to fill.

---

## 6. Mission operations

### 6.1 Mission architecture before vehicle design

The most important decision in Long Ascent is usually not which engine to use. It is **how many vehicles are involved, where each one is assembled, and where its propellant comes from**.

Supported architectures include:

- **Single integrated stack:** a launch vehicle whose upper stage is the payload. Good for small satellite launches and early lunar probes.
- **Launcher plus separate spacecraft:** the spacecraft is delivered to LEO as payload, then uses its own propulsion for the rest of the mission. This is the default for reusable tugs, landers, and crewed transfer vehicles.
- **Distributed lift:** a large mission is split across several launches. Cargo, fuel, habitats, and crew are delivered separately, then assembled or berthed at an orbital station or depot.
- **Orbital refueling:** a transfer vehicle launches with enough propellant to reach a depot, fills up, and then departs on a much larger delta-v budget than its launch vehicle could deliver directly.
- **Lunar or Mars propellant production:** a locally produced propellant supply replaces some or all of the Earth-launched propellant. This is the central unlock of the mid-game.
- **Pre-deployment:** uncrewed cargo and return vehicles arrive at Mars months or years before the crew. This is slower but much cheaper and safer than a single monolithic expedition.

The Mission Planner presents these architectures as templates, but does not force them. A player can create a mission with any number of vehicles and legs.

### 6.2 Planning a mission

The planner is a constraint solver with a human in the loop:

1. **Pick the objective.** Accept a contract, start a grant milestone, resupply a site, deliver a crew, deploy infrastructure, or conduct science.
2. **Set the manifest.** Choose payload mass and volume, crew, cargo, and any equipment kits (heat shield, landing legs, extra life support, surface power, rovers).
3. **Generate options.** The planner proposes mission architectures from the player's blueprint library and available launch vehicles. For a new mission, it can also ask the Design Bureau for a minimum-cost vehicle that meets the requirement.
4. **Choose a route and date.** Search transfer windows and arrival dates. The route can include gravity assists only if a flyby naturally appears in the patched-conic solution; there is no dedicated multi-flyby optimizer at launch.
5. **Review the budget.** See stage-by-stage delta-v, TWR at each burn, propellant mass and type, life support days, power margin, cost, reliability, and reserve. The planner flags each constraint that fails.
6. **Review the schedule.** Reserve launch slots, manufacturing slots, and crew training. See every future game-time event that the mission will create.
7. **Run it in simulation mode.** The entire mission can be simulated on the client without spending money or time.
8. **Commit.** The server revalidates all constraints, spends the money, and starts the mission.

For a simple satellite launch, steps 4–6 can be automated. For a crewed Mars expedition, the player will revisit the plan many times.

**Rendezvous planning.** A mission can target a moving object, not just an orbit. The planner solves a Lambert transfer from the vehicle's current orbit to a target's predicted position at a chosen arrival time, then phases the departure to match. If no solution exists within the delta-v budget, it tells the player whether the problem is timing, plane, or energy.

**Reserve policy.** Every mission has a reserve policy: a minimum amount of delta-v, life support, power, or cash held back. The default is 5% delta-v and a three-day life-support reserve. The reserve is shown separately and cannot be spent without an explicit override.

### 6.3 Launch, ascent, and Earth return

Launching from a surface is abstracted, not manually flown.

- From Earth, the mission begins with a generated **ascent profile**. The vehicle rolls out, launches, stages, and inserts its payload into the target orbit. The player can watch a cinematic sequence or skip to orbit.
- Ascent feasibility is determined at design time by the generator: TWR at ignition, stage delta-v, fairing volume, and launch-site limits must all be satisfied.
- The game includes the losses from gravity and atmosphere in the Earth surface-to-orbit delta-v requirement. The generator uses the appropriate effective specific impulse for the first-stage engine in atmosphere. There is no atmospheric drag model at run time.
- Launch outcomes are resolved at checkpoints: liftoff, each staging event, and orbit insertion. A failure may cause an abort, an engine-out situation, a payload loss, or loss of the vehicle. A crewed vehicle with an escape system may save the crew at the cost of the mission.
- **Earth return** is a separate terminal event. The player selects an entry/landing kit; the game charges its mass and cost and rolls entry success. Reusable launch vehicle recovery is treated as a manufacturing/launch-cost system rather than a repeated manual landing; the player designs for recovery capability and the operation resolves as a reliability roll with a recovery fee.

For surface launches from the Moon or Mars, the same abstraction applies with the local loss parameters. A lunar ascent is airless and cheaper; a Mars ascent needs methalox or other locally producible propellant to be economically sustainable.

**Why not simulate launches?** Atmospheric flight, aerodynamic stability, steering losses, and engine throttling are exactly the parts the design brief asks us to avoid. Abstracting launch keeps the focus on mission architecture and lets the same vehicle generator work consistently from a small lunar hopper to a heavy Earth launch vehicle. The cinematic still gives the generated vehicle a moment of spectacle.

### 6.4 Maneuvers and flight modes

In orbit, a spacecraft follows its trajectory until a planned **maneuver node** is executed.

A maneuver node contains:

- execution time;
- delta-v vector in the local orbital frame (prograde, normal, radial);
- a target orbit preview;
- an estimated burn duration and propellant mass;
- a command policy (Auto, Review, or Hold).

The player sees a predicted post-burn orbit. A burn can be planned as an impulsive approximation and then executed as a finite burn centered on the node. The server calculates how close the actual result is to the plan. Small errors are normal; the game shows a "burn accuracy" report and adjusts the orbit.

**Execution modes**

| Mode | Who is in control | When to use |
| --- | --- | --- |
| **Autopilot burn** | The flight computer points the vehicle and throttles to the target vector, stopping when the measured delta-v matches the plan. | Routine burns; standard for cargo. Requires a suitable flight computer and attitude authority. |
| **Manual burn** | The pilot controls throttle and attitude; the flight computer can hold attitude and show guidance. Time warp is locked to 1× while the engine is lit. | Precision or when the flight computer is degraded. |
| **SAS attitude modes** | Stability, prograde, retrograde, normal, radial, target, and maneuver hold. | Docking, precision burns, pointing instruments. |
| **Coast** | No engine; the orbit is integrated analytically. | Most of the mission. |

Attitude control uses reaction wheels powered by electricity and, when greater torque is needed, RCS thrusters consuming propellant. The game does not model aerodynamic control surfaces. A press of the warp key while the engine is burning is refused; the UI explains why.

**Orbital map view.** The player can switch between the 3D flight view and an orbital map that shows predicted trajectories, SOIs, and encounter markers. Time warp is displayed on the map, not only in the 3D view. In warp above 1× the 3D camera becomes a cinematic or map mode; there is no continuous full-detail simulation of a coasting spacecraft.

### 6.5 Docking

Docking is the signature hands-on skill of the game. It is also a systems interaction: mass, propellant, crews, power, and resources flow through the connection.

**Port types**

| Port class | Hatches/utility | Typical limit | Use |
| --- | --- | --- | --- |
| **Light** | Crew and small cargo | Small modules, cargo pods | Capsules, probes, small spacecraft |
| **Standard** | Crew, power, data, small fluid lines | Small station modules, orbital tugs | The workhorse port; most spacecraft use it |
| **Heavy** | Crew, power, data, high-flow propellant lines | Large station cores, propellant depots | Large infrastructure, fuel transfer at scale |

Ports are androgynous: the approaching vehicle is the active side and the target is the passive side, regardless of which vehicle is larger. Ports of the same class mate directly; mixed classes require a short adapter ring. The smaller class always governs structural load. Larger ports can pass more power, data, and propellant; a Light port is enough for crew transfer, but it cannot support a heavy station under acceleration.

**The docking sequence**

1. **Approach.** The pilot closes to the target and selects a specific port as the target. The relative navigation display shows range, closing rate, lateral offset, and angular misalignment.
2. **Capture permission.** In a Program, the target's custodian or custodian's role-holder receives a docking permit request. If docking is pre-authorized for that port, the request is skipped. A permit is required before the final capture, not before the approach.
3. **Alignment.** The pilot uses translation and rotation RCS in the target's local orbital frame to align within the port's capture envelope. SAS target mode helps hold attitude; a docking computer can fly the final approach automatically if researched.
4. **Soft capture.** If relative position and velocity are within limits, the pilot requests capture. The server checks the state and locks the ports together. A mismatch or excessive closing speed results in a bounce, possible damage, and the need to re-approach.
5. **Hard dock.** The ring retracts, seals, and the structural and utility connections engage. This takes a short amount of game time and may fail if a seal or mechanism is faulty.
6. **Pressurization and systems.** Crew transfer requires pressure equalization and breathable atmosphere on both sides. Power, data, and propellant connections can be enabled independently.
7. **Undock.** The player selects an undock command. The vehicle receives a small separation impulse; both objects become independent again. The server checks that ports are not under load from an active burn.

**Capture limits (design starting points)**

| Port class | Lateral offset | Angular error | Closing speed | Lateral speed |
| --- | ---: | ---: | ---: | ---: |
| Light | 0.12 m | 5° | 0.08 m/s | 0.03 m/s |
| Standard | 0.20 m | 6° | 0.15 m/s | 0.05 m/s |
| Heavy | 0.30 m | 4° | 0.20 m/s | 0.04 m/s |

These numbers are deliberately tight enough to make docking a skill, but generous enough for a keyboard and a 150 ms network delay in assisted mode. The Assisted difficulty enlarges the envelopes and strengthens the docking assist. Sandbox can turn the port limits off entirely.

**Composite objects.** Once docked, the two vehicles become a single **stack**. The server computes the new center of mass, inertia, and orbital state. The stack is a graph of connected parts, not a single rigid mesh. A stack can have branches (a station with several docked vehicles), and resources can flow through enabled connections.

The stack can only accelerate at the rate its weakest port load rating allows. A player can dock a small capsule to a massive depot, but cannot then fire a heavy engine through that port and expect the connection to survive. This creates a real design reason to use heavy ports for station cores and propulsion modules.

**Flight control in a stack.** The pilot can select which docked modules' engines and reaction wheels are active. A docking target may be a port on a station that is itself moving or rotating; station-keeping is available for station custodians. The nearest hazards are collision with solar arrays and radiators; the game uses simple bounding volumes and warns before the final approach.

**Multiplayer behavior.** The pilot is whoever holds the active seat. The target custodian can pre-authorize capture or approve it in real time. If the target is owned by the same member, the permit is automatic. There is no scenario in which one member can be forced into a dock they did not approve, except by a Program Director overriding permissions.

### 6.6 Orbital refueling and propellant management

Refueling is the connective tissue of the mid- and late-game economy. It makes reusable vehicles possible, makes lunar ISRU valuable, and makes Mars missions affordable.

**How a transfer works**

1. Two vehicles must be docked, or a vehicle and a depot must be connected through compatible fluid lines.
2. The transfer UI lists source and destination tanks by propellant and amount. The player chooses the mass to move, the pump mode, and whether to keep a reserve.
3. The server checks port compatibility, pressure, power for pumps, tank capacity, and available propellant.
4. Transfer proceeds over game time at a rate determined by port class and equipment. It can be accelerated with time warp as long as no other event blocks the clock.
5. Propellant lands in destination tanks. Some transfer loss may occur for cryogenic propellants through small ports or poorly insulated lines.
6. The transaction is logged: who transferred what, from which vehicle, and when.

Propellant cannot be conjured. Every kilogram in a tank was produced, launched, or mined, and every transfer conserves mass apart from modeled boiloff and transfer losses. This is a hard invariant enforced by the server.

**Propellant types and handling**

| Propellant | Boiloff (passive, at Earth orbit) | Other characteristics |
| --- | ---: | --- |
| RP-1/LOX | LOX ~0.1%/day; RP-1 negligible | Kerosene is dense and easy to store; LOX still needs cryogenic handling. |
| Methane/LOX | CH4 ~0.2–0.4%/day; LOX ~0.1%/day | Produced on Mars via Sabatier; good compromise density, Isp, and storability. |
| Hydrogen/LOX | LH2 ~1.0–2.0%/day; LOX ~0.1%/day | Best chemical Isp, worst density and boiloff; needs large tanks or active cooling. |
| Hypergolic (e.g., NTO/MMH) | Essentially storable | Reliable, simple, but expensive and toxic; useful for satellites and RCS. |
| Xenon / krypton / argon | None | Electric propulsion; small tank volume for xenon, lower performance for argon. |
| Hydrogen for nuclear thermal | High boiloff | High Isp; late-game infrastructure and shielding. |

These percentages are starting values for game balance, not engineering specifications. They make the trade between hydrogen's high performance and its operational pain real. The lunar south pole's shadowed ice and low temperatures, plus future zero-boiloff technology, can tip the balance.

**Depots.** A depot is simply a station or free-flying stack whose purpose is to store propellant. It can be passive or active. Active depots consume power for cryocoolers and pumps. Depots expose a local market and can sell propellant to visiting NPC traffic and, later, to other members' missions. The depot's price is a Program decision.

**Tankers.** A tanker is a reusable spacecraft optimized to move propellant from a production site to a depot or a departing mission. Tanker economics are driven by port size, boiloff, and the number of trips between refuels. The generator can design a tanker from a payload/propellant requirement and a port specification, like any other spacecraft.

**In-flight refueling.** A mission can include a rendezvous with a tanker or depot. The mission planner treats the refueling event as a mission leg and calculates the new mass and delta-v after the transfer. If the rendezvous slips, the mission waits; it does not silently refuel.

**Lunar fueling.** The lunar economy initially exists to serve the Program's own Mars ambitions. Water ice from a polar site is electrolyzed into oxygen and hydrogen; a depot at low lunar orbit sells the propellant to a Mars transfer vehicle that was launched mostly empty from Earth. The savings are real: every kilogram of fuel not lifted from Earth is a kilogram of launch capacity available for payload or crew. The same logic later applies to Mars, where methane and oxygen can be produced from the atmosphere and ice. A settlement's propellant self-sufficiency is a direct measure of how much of this cycle it has closed.

### 6.7 Failures, aborts, and rescue

Reliability is a design output, not a hidden property. The generator reports a reliability estimate with a confidence range; the range narrows after successful flights of the same design and engine family. A brand-new human-rated vehicle is not trusted until it has flown and been certified.

Failures have families rather than a single "explosion" outcome:

| Failure family | Typical effect | Responses |
| --- | --- | --- |
| Engine underperformance or shutdown | Less thrust, lower delta-v, longer burn, possible inability to land | Burn longer, light another engine, abort, use a reserve; if a crewed vehicle, deploy the escape system if available. |
| Propellant leak | Gradual mass loss | Isolate tanks, use another tank, shorten the mission, head for a depot or abort. |
| Valve or plumbing fault | Cannot throttle, restart, or transfer propellant | Use backup paths, switch engines, postpone docking/refueling, manual workaround. |
| Avionics fault | Autopilot unavailable or unreliable | Fly manually, hold attitude, use a backup computer. |
| Docking mechanism fault | No capture or no hard dock | Abort approach, try another port, hold station, dispatch a repair mission. |
| Power failure | Life support, ISRU, or reaction wheels degrade | Load shed, use battery reserves, deploy emergency solar arrays, reduce crew activity. |
| Life support fault | CO2, oxygen, or water problem | Emergency reserves, abort to Earth or the nearest safe habitat, send resupply. |
| Crew illness or injury | Mission capacity reduced | Medical treatment, abort, evacuation, or rescue. |
| Structural/thermal event | Component damaged or lost | Isolate the affected module, abandon the mission segment, rescue the crew. |

The server rolls failures at visible checkpoints and reports the cause. The player sees the effect in the UI and chooses a response. Catastrophic outcomes are possible—launch vehicles can be lost and crews can die—but they should follow a failure to respond to visible causes, not be the first indication that anything was wrong. A rescue mission is always an option if the Program can afford one and the crew can survive the wait.

**Abort modes.** Every crewed mission plan has an abort plan: return to the departure body, return to the nearest depot, or hold in orbit. The plan is a sequence of available delta-v options, not a single button that magically guarantees safety. The mission planner shows how much delta-v, life support, and time each abort costs.

### 6.8 Mission reports and learning

After a mission, the Program receives a report:

- contract or grant outcome and payment;
- actual versus planned delta-v;
- mass, cost, and revenue;
- failures, repairs, and deviations;
- crew hours, health changes, and experience gained;
- research data and site discoveries;
- a shareable summary card and a persistent log entry.

The report is the narrative payoff and the input to the next iteration. Blueprints that flew well can be certified, reused, or sold. A Program's firsts—first orbit, first docking, first lunar landing, first Mars return—are recorded permanently.

---

## 7. Procedural vehicles

### 7.1 The spec, not the parts

A vehicle blueprint is the result of a **VehicleSpec**, not a list of components. That distinction has consequences:

- Two players with the same spec and technology state always get the same vehicle and performance.
- A blueprint can be transmitted as a few hundred bytes and regenerated as geometry on any client.
- Upgrading an engine family or a structural material after fabrication does not magically change existing hardware; new builds use the new technology. Blueprints record the solver and tech version used.
- The server can validate a design without trusting a mesh or a client-calculated mass. It regenerates the authoritative result from the spec.

The player interacts with the spec through a form with meaningful engineering questions, and with the result through an inspectable mass budget, stage table, cost sheet, reliability card, and 3D model.

### 7.2 Inputs

Some inputs are always present; others appear only for particular archetypes.

| Input | Meaning |
| --- | --- |
| **Archetype** | Launch vehicle, in-space spacecraft, lander, tug/tanker, satellite, integrated mission, or facility module. |
| **Origin and destination** | Earth surface, LEO, cislunar space, lunar surface, Mars orbit, Mars surface, etc. |
| **Mission profile** | The sequence of legs the vehicle must fly. Filled from the Mission Planner or chosen from a template. |
| **Payload** | Mass, diameter, height, pressurized volume, crew seats, power demand, docking ports, special equipment. |
| **Delta-v requirement** | Total mission delta-v, usually supplied by the planner; colloquially the "max delta-v" field in the UI. The generator adds a reserve and reports actual capability. |
| **Engine family** | Chemical, solid, nuclear thermal, electric, or automatic selection. An advanced mode allows different families per stage. |
| **Propellant** | Follows the engine family; the player can choose among compatible propellants. |
| **Stage count** | Number of propulsion stages the vehicle may use. The generator decides how to split delta-v between them. |
| **Reuse** | Which stages must be recoverable, and on which body. |
| **Human rating** | Whether the vehicle must meet crew-safety requirements. |
| **Constraints** | Maximum diameter and height, launch-site limits, minimum TWR at each body, maximum acceleration, cost ceiling, build-time limit, port class. |
| **Priority** | Cost, mass, reliability, or schedule. Changes the optimizer's objective; never changes the physical outcome. |
| **Reserve** | Extra delta-v and propellant margin. |

The "max delta-v" from the original brief is therefore treated as the mission requirement in the UI, while the generated vehicle's actual delta-v is always at least that requirement plus reserve. A player who wants a vehicle with more capability can raise the requirement or reserve; a player who wants to shave cost can accept more risk and a smaller reserve.

### 7.3 Vehicle archetypes

The same solver has several front ends:

- **Launch vehicle.** Starts on a surface, ends in a specified orbit. Must have first-stage TWR, a fairing, and launch-site compatibility. It can be expendable or partially reusable.
- **In-space spacecraft.** Starts in an orbit and executes a mission profile of burns and coasts. It may be a tug, tanker, lander, orbital transfer vehicle, or crew ship.
- **Lander.** A spacecraft with a descent leg, surface stay, and usually an ascent leg. It may require landing gear, EDL kit, and local-propellant compatibility.
- **Satellite.** A small uncrewed payload with power, instruments, and communications; generated from customer requirements or the player's service design. It is often a payload, not a launch vehicle.
- **Integrated mission.** A launcher plus one or more upper-stack spacecraft, generated together from a single requirement. This is the fast path for new players; experienced players split it into separate blueprints for reuse and orbital assembly.
- **Facility module.** A habitat, tank farm, solar array, ISRU plant, or docking node generated to meet capacity requirements. It shares primitives with the vehicle generator.

The central rule is that **all powered flight hardware is generated from performance requirements**. The difference is only what part of the mission the hardware is responsible for.

### 7.4 Mass model

The design uses a deliberately transparent mass model. The engine is a parametric family, not a fixed part:

- a stage has a payload mass \(P\), a propellant mass \(m_p\), a structural coefficient \(k\), and an engine mass \(e\);
- \(k\) is the mass of tanks, thrust structure, insulation, and plumbing per kilogram of propellant, excluding the engine;
- the stage's dry mass is \(k m_p + e\);
- the initial mass is \(M_0 = P + (1+k)m_p + e\), and the final mass after the burn is \(M_f = P + k m_p + e\);
- the rocket equation gives \(R = M_0/M_f = e^{\Delta v/(g_0 I_{sp})}\).

Solving for propellant mass gives the useful closed form

\[
m_p = \frac{(R-1)(P+e)}{1+k-Rk}.
\]

The denominator must be positive. If \(1+k-Rk \le 0\), no amount of propellant can achieve that delta-v with that structure and engine mass; adding stages, reducing engine mass, or choosing a better structural coefficient is required. This is a clean infeasibility test and avoids nonsense designs.

The stage engine mass itself depends on required thrust. For a stage that must accelerate at a minimum thrust-to-weight ratio \(T_w\) in local gravity \(g\), the required thrust is

\[
T_{req} = T_w \, g \, M_0.
\]

The number of engines is the ceiling of \(T_{req}\) divided by the thrust of one engine in the family. Adding engines increases \(e\), which increases \(M_0\) and can require another engine. The solver iterates to a fixed point. Upper stages that are only used in vacuum may have a low or zero minimum TWR; landing stages need enough thrust to hover or slow down, and optionally deep throttling.

Engines are not free-floating parameters: each family has a thrust range, a thrust-to-weight ratio, an Isp range, throttle limits, restart capability, cost per unit, and a mass per unit. The generator may choose the engine count and scale within a family's allowable range, but it cannot silently invent a better engine than the technology allows.

### 7.5 Generator algorithm

The generator has four nested decisions: mission architecture, stage count, engine assignment, and continuous sizing.

**Step 1 — Normalize the mission profile.**  
Convert the route into legs with start/end bodies, required delta-v, local gravity, atmosphere flag, payload state, and thrust constraints. Add the reserve.

**Step 2 — Choose an archetype and stage assignment.**  
For a two-stage Earth launch vehicle, stage 1 is the atmospheric first stage and stage 2 is the upper stage. For a lunar lander, the stages may be a descent stage and an ascent stage. The player can force a stage count; an "Auto" option searches a small range and returns the best trade-off.

**Step 3 — Enumerate engine candidates.**  
For each stage role, list engine families and variants allowed by technology, propellant compatibility, atmospheric use, human rating, and reuse. If the player names an engine family, only that family (and its allowed variants) is considered. For each candidate, choose initial thrust class and count.

**Step 4 — Compute masses by fixed-point iteration.**  
Starting from the top stage, carry the payload mass down to each stage. For each stage, solve for propellant mass, dry mass, and engine count. Enforce TWR and minimum/maximum acceleration. Repeat until engine counts and masses stop changing.

**Step 5 — Optimize the stage delta-v split.**  
For a given stage count and engine assignment, search over how much delta-v each stage supplies. More delta-v on a stage increases its exponential mass cost; too little wastes upper-stage capability. The objective is a weighted combination of cost, gross mass, and reliability, selected by the player's priority. The search uses deterministic initialization followed by a derivative-free or projected-gradient refinement. Engineering constraints are hard constraints; the optimizer must return a feasible design or an explanation.

**Step 6 — Size geometry and check packaging.**  
Compute propellant volumes from mixture ratio and density; choose tank diameter and length; fit stages under the fairing; check slenderness, diameter limits, height limits, and payload envelope. Generate engine arrangements, landing gear, fins or recovery hardware, and docking ports.

**Step 7 — Cost, reliability, and schedule.**  
Apply manufacturing cost models for dry mass, engines, avionics, fairing, recovery kits, human rating, and test requirements. Estimate reliability with a component-count and heritage model. Estimate build time from mass, engine count, and factory capacity.

**Step 8 — Produce the blueprint and mesh recipe.**  
Store the canonical spec, solver version, technology state, and result summary. Geometry is generated from the result's dimensions and engine choices; it is not stored as vertex data in the blueprint.

The solver is deterministic. Given the same spec, tech, and solver version, it returns the same blueprint on client and server. Version changes are treated as blueprint migrations, not silent rewrites of existing hardware.

### 7.6 Engine and propellant families

The following families are starting content. Values are game-tuning ranges, not engineering datasheets.

| Family | Propellant | Vacuum Isp (s) | Sea-level Isp (s) | Thrust class | Notes |
| --- | --- | ---: | ---: | --- | --- |
| **Kerolox gas generator** | RP-1/LOX | 330–345 | 290–305 | 0.3–1.0 MN | Tier 1; cheap, dense, simple; limited restart. |
| **Kerolox staged combustion** | RP-1/LOX | 345–355 | 305–320 | 0.8–2.0 MN | Tier 2; higher performance and cost. |
| **Methalox staged combustion** | CH4/LOX | 350–365 | 320–335 | 0.5–2.5 MN | Tier 2; reusable, restartable, Mars-compatible. |
| **Methalox full-flow staged combustion** | CH4/LOX | 365–375 | 330–340 | 1.0–3.0 MN | Tier 3; high performance, expensive, reusable. |
| **Hydrolox expander** | LH2/LOX | 440–455 | 350–370 | 0.1–0.5 MN | Tier 2; high Isp, low density, cryogenic handling. |
| **Hydrolox staged combustion** | LH2/LOX | 450–465 | 365–385 | 1.0–3.0 MN | Tier 3; high performance and cost. |
| **Hypergolic pressure-fed** | NTO/MMH | 300–320 | 275–295 | 0.005–0.2 MN | Tier 1/2; storable, reliable, toxic, expensive; good for satellites and RCS. |
| **Solid rocket booster** | HTPB/APCP | 255–270 | 245–260 | 0.5–5.0 MN | Tier 1; high thrust, cheap, cannot throttle or restart; parallel boosters. |
| **Nuclear thermal** | LH2 | 800–950 | — | 0.1–0.5 MN | Tier 4; high Isp, vacuum use, shielding and infrastructure; late game. |
| **Hall-effect thruster** | Xe/Kr/Ar | 1,500–2,000 | — | 0.1–1 N | Tier 3/4; electric power, very low thrust, high Isp; orbital tugs. |
| **Gridded ion thruster** | Xe/Kr | 2,500–4,000 | — | 0.01–0.3 N | Tier 4; even lower thrust, high Isp, long burns. |
| **Monopropellant RCS** | Hydrazine or green monopropellant | 210–230 | — | 0.1–5 kN | Small attitude/translation thrusters; not a main stage engine. |

Density and boiloff matter as much as Isp. Kerolox is dense and easy to handle but not producible on Mars. Methalox is less dense but can be made from Martian CO2 and water, and it can be reused. Hydrolox has excellent Isp but needs huge tanks and suffers boiloff. Hypergolics are storable and simple but costly and toxic. The generator reports the mass and volume consequences, so the player feels the trade-off without needing to memorize engine tables.

The engine count is chosen by the generator. A player who wants a particular visual style can add an "engine count hint" in advanced mode, but the solver will reject it if the resulting TWR or acceleration is infeasible.

### 7.7 Constraints and feasibility feedback

A generator that only says "impossible" is a bad generator. The Design Bureau reports exactly which constraint failed and why:

- "Two stages of kerolox cannot deliver 8 t to this orbit at the selected cost ceiling. Adding a third stage reduces gross mass by 14 t but increases engine count by two."
- "The first stage has TWR 1.08 at ignition; the minimum is 1.20. Add 20% more thrust, use parallel boosters, or reduce payload."
- "LH2 propellant requires 63 m³ of tank volume at the selected diameter; the stage would exceed the height limit. Increase diameter or use methalox."
- "The vehicle can reach LEO, but there is no delta-v left for the required reserve. Increase propellant load or reduce payload."
- "The landing stage cannot throttle below 70%. Hover TWR would exceed 1.25 at the end of the descent; use a different engine family or add a dedicated landing engine."

The solver can also return a **near-feasible design** shown with red constraints. The player can click each suggestion to apply it and regenerate. This is more useful than silently relaxing an input.

Input validation is part of the design:

- negative or zero payload mass is rejected;
- a stage count of zero is invalid;
- a propellant must be compatible with every engine in its stage;
- a reusable stage must reserve recovery delta-v and mass;
- a human-rated vehicle must meet safety and test requirements;
- a payload must fit the fairing; a facility must fit its launch or landing site.

The generator never returns a vehicle with negative mass, a negative delta-v, a denominator below zero, or a stage that cannot lift the stack above it.

### 7.8 Worked example: a reusable orbital tug

This example uses the mass model without engine-count iteration to show the arithmetic. The engine mass is included as a fixed 1,200 kg.

**Requirement:** a single-stage orbital tug, 10,000 kg payload, 3,000 m/s of delta-v, methalox engine with \(I_{sp}=350\) s, structural coefficient \(k=0.09\), engine mass 1,200 kg.

\[
R = e^{3000/(9.80665 \times 350)} = 2.397
\]

\[
m_p = \frac{(2.397-1)(10{,}000+1{,}200)}{1+0.09-2.397(0.09)}
     \approx 17{,}890\ \text{kg}
\]

The stage dry mass is \(0.09 \times 17{,}890 + 1{,}200 \approx 2{,}810\) kg, so the tug's gross mass is about **30,700 kg** and its final mass is about 12,800 kg. The wet mass ratio is 2.397, as expected.

At an engine thrust of 60 kN, propellant mass flow is about 17.5 kg/s, so the burn takes roughly 1,020 seconds—17 minutes. With methane/LOX at an oxidizer-to-fuel ratio of 3.6, the propellant volume is about 21.5 m³, which sets the tank diameter and stage length. Those dimensions feed the procedural mesh and the stage's aerodynamic-style exterior geometry, but no aerodynamics are evaluated.

### 7.9 A second worked example: why stage count matters

Take the same 10,000 kg payload, 6,000 m/s total delta-v, \(I_{sp}=350\) s, and \(k=0.08\), ignoring engine mass for clarity. Split the delta-v equally across the available stages. The gross mass changes as follows:

| Stages | Gross mass | Comment |
| ---: | ---: | --- |
| 1 | 92.6 t | Structure must survive the whole burn; exponential penalty is severe. |
| 2 | 72.8 t | A large improvement for the cost of an extra stage. |
| 3 | 69.9 t | Diminishing returns; engine and avionics mass may erase the gain. |
| 4 | 68.7 t | Almost certainly worse once real engine mass and cost are included. |

The generator's optimizer would choose between two and three stages depending on engine mass, cost, and the priority. This is exactly the kind of trade a player can learn to reason about. The actual design may add engine mass and parallel boosters for TWR, which is why the UI always shows the final result rather than expecting the player to do the arithmetic.

### 7.10 Blueprints, variants, and manufacturing

A **blueprint** is a named vehicle specification plus a generated result at a particular technology and solver version. It has:

- a stable identifier and a human-readable name;
- a spec and a solver version;
- a performance summary, cost breakdown, and reliability estimate;
- a 3D geometry seed;
- a revision history;
- a share code that can be copied to another Program.

Players can fork a blueprint, adjust requirements, and save a new revision. Existing vehicles keep the revision they were built with. A refit can install a new engine or add a landing kit if the vehicle is at a facility with the right capabilities; otherwise it must be retired or used as-is.

**Manufacturing**

- Each build order reserves factory capacity, engines, and a launch slot.
- Build time depends on dry mass, engine count, complexity, and factory technology.
- A learning curve reduces cost for each doubling of cumulative production of a family, down to a floor. It represents tooling and process improvement, not free technology.
- A vehicle can be expendable, partially reusable, or fully reusable depending on its design. Reusable stages require recovery hardware, landing propellant, and a recovery operation; the cost model amortizes the stage over its expected number of flights.
- Uncrewed test flights can reduce uncertainty and unlock human rating. Test flights consume a vehicle and a launch slot but pay no revenue.
- Batch orders are cheaper per unit but tie up cash and factory time. This is a real planning decision.

### 7.11 Procedural appearance and identity

Generated rockets should look like plausible vehicles, not identical cylinders with different colors. Geometry is derived from:

- stage diameter and length;
- engine count and nozzle size;
- propellant type (tank insulation, color bands, plumbing);
- fairing size and payload type;
- boosters, fins, landing legs, grid fins, or recovery hardware;
- solar arrays, radiators, antennas, docking ports, and trusses for spacecraft;
- crew capsules, windows, hatches, and escape towers for human-rated vehicles;
- livery colors, icons, and vehicle names from the Program.

The meshes are assembled from procedural primitives and cached by a geometry hash. Repeated modules (for example, ten identical satellites or a ring of tanks) can be instanced. A blueprint reveal in the Design Bureau rotates the generated vehicle and highlights stages as the player reads the performance card.

Names are generated deterministically (a family name plus a number) and can be changed. A rocket that lands a crew on Mars should feel like *your* rocket, even though you never placed a tank by hand.

---

## 8. Stations, settlements, and industry

### 8.1 Functional modules, generated layouts

Stations and surface bases are assembled from functional modules: power, life support, habitation, laboratory, greenhouse, storage, docking, ISRU, workshop, landing pad, hospitality, medical, and communications. The player chooses modules by capability and capacity, not by clicking individual pipes and hatches. The settlement planner generates a layout that satisfies structural, power, and port constraints.

| Module category | Primary function | Key stats |
| --- | --- | --- |
| **Node / hub** | Structural core, docking ports, utility routing | Port count and class, internal volume |
| **Habitation** | Crew and resident housing | Berths, comfort, privacy, radiation shielding |
| **Life support** | CO2 removal, oxygen generation, water recycling | Crew capacity, closure percentages, power draw, reserves |
| **Laboratory** | Research and instrument operations | Research slots, power, crew requirement |
| **Greenhouse** | Food and oxygen production | Food yield, water use, power, light/day-night demand |
| **Power** | Solar arrays, batteries, fission reactors | Generation, storage, day/night profile |
| **Radiator / thermal** | Heat rejection for power, ISRU, cryocoolers | Heat rejection capacity |
| **Tank farm / depot** | Propellant and water storage | Capacity by resource, boiloff rate, active cooling |
| **ISRU plant** | Resource extraction and refining | Recipes, throughput, power, crew, input/output storage |
| **Workshop / shipyard** | Local fabrication, repair, refit, or assembly | Construction rate, mass limit, materials demand |
| **Docking / berthing** | Visiting vehicle ports and cargo transfer | Port class, count, cargo handling rate |
| **Hospitality** | Tourism lodging and services | Tourist capacity, comfort, privacy, safety rating |
| **Medical** | Crew health, radiation treatment, telemedicine | Health capacity, medical supplies |
| **Landing pad** | Surface landing and launch support | Vehicle mass/height limit, dust control, refueling hookup |
| **Communications / navigation** | Local coverage and data services | Coverage, bandwidth; may unlock service contracts |
| **Assembly truss** | Large orbital structures and module attachment | Structural capacity, construction slots |

The distinction between "module" and "part" is important: a module is a functional unit with capacity and cost, while its shape, layout, and internals are generated. A player can order a "six-person habitat with 30 days of independent life support" and the game decides how many berths, tanks, and radiators that requires.

### 8.2 Building and expanding a settlement

**Earth launch-base facilities.** A ground base such as Meridian Base uses the same capacity-based framework but a different module set: launch pads (vehicle diameter/mass limit, launch cadence, range fee), integration hangars (build and integration rate), mission control (concurrent missions, automation), tracking and range services (launch windows, fees), propellant farms (storage and feed rate), and assembly tooling. Upgrading a pad or hangar is a capital expense and a time sink; it gates the vehicle sizes and launch rates available to the Program. The starting base has one medium-lift pad, a small hangar, basic mission control, a tracking dish, and a basic propellant farm.

Construction is physical and can be interrupted:

- **Orbital modules** are launched as payloads and berthed/docked to the station. The connecting port must exist and be compatible; if it does not, the module cannot attach.
- **Surface prefabs** are landed by a cargo lander, placed at a site, and commissioned by crew or robots. A landing pad or crane may be required for heavy modules.
- **In-situ construction** uses local materials and a workshop to fabricate expansion modules, trusses, or landing pads. It is cheaper in launch mass but needs industry, power, and time.
- **Upgrades** can retrofit a module (for example, add water recycling or radiation shielding) if the settlement has a workshop and spare parts.

Every structure has a mass, power balance, heat rejection requirement, crew requirement, and maintenance load. A station that takes a new module without enough power simply browns out; life support and production are prioritized, and the UI explains the shortage before the build is committed.

### 8.3 Life support and crew needs

Life support is deliberately coarse but not hand-waved. The planning numbers are per person per day and are starting values:

| Consumable | Open-loop use | Typical advanced recycling | Notes |
| --- | ---: | ---: | --- |
| Oxygen | ~0.84 kg | 90–98% closed | Electrolysis and CO2 scrubbing; emergency reserve required. |
| Water | ~3.6 kg (drinking, food, hygiene) | 85–98% closed | Urine and condensate recycling; water is also an ISRU input. |
| Food | ~1.8 kg dry | Greenhouses can supply 30–80% | Fresh food improves morale; closed food loops are late-game. |
| Power | Varies with module and crew | — | Solar eclipse, day/night cycles, and ISRU load must be modeled. |
| Medical and spare consumables | Small but non-zero | Local manufacturing can reduce imports | Affects long-duration autonomy. |

Life support has a reserve. A station with 30 days of reserve is not "safe" if the next resupply is 90 days away. The UI shows reserve days at current consumption and the effect of adding crew or recycling modules.

### 8.4 ISRU recipes

In-situ resource utilization is the industrial heart of the mid-game. Recipes are mass-balanced and use power, heat rejection, and equipment:

| Recipe | Inputs | Outputs | Where | Notes |
| --- | --- | --- | --- | --- |
| **Ice extraction** | Lunar or Martian regolith/ice | Water | Moon, Mars, Ceres, carbonaceous asteroids | Power- and heat-intensive; site ice concentration matters. |
| **Water electrolysis** | Water | Oxygen + hydrogen | Anywhere with water and power | 1 kg water → 0.888 kg O2 + 0.112 kg H2. |
| **Sabatier reaction** | CO2 + H2 | Methane + water | Mars, carbonaceous bodies with CO2 | With water electrolysis, net 44 g CO2 + 36 g H2O → 16 g CH4 + 64 g O2. |
| **Methalox propellant** | Methane + oxygen | CH4/LOX mixture | Mars | Produces ascent propellant for Mars missions. |
| **Regolith electrolysis** | Metal oxides / regolith | Oxygen + structural metals | Moon, Mars, asteroids | High power; feeds local construction. |
| **Hydrolox propellant** | Hydrogen + oxygen | LH2/LOX mixture | Moon, any water source | Requires cryogenic storage and significant power. |
| **Greenhouse food** | Water, CO2, nutrients, light | Food + oxygen | Stations and settlements | Power-hungry; improves closure and morale. |
| **Parts fabrication** | Structural material + electronics | Spare parts | Workshops | Requires imported electronics early; later local production. |
| **Asteroid processing** | Carbonaceous or metallic asteroids | Water, metals, volatiles | Belt | Low gravity but high transport cost; the basis of the belt economy. |

The ratios are real stoichiometry where practical. The game abstracts equipment design: a "Sabatier plant" is generated and sized from a target throughput, available power, and required storage. Power is the key constraint. A plant that can make propellant but only when the Sun is up may not be able to keep a cryogenic depot full.

The economic point of ISRU is not to sell infinite resources to an NPC market. It is to **avoid launching mass from Earth**. Every kilogram of propellant made on the Moon and consumed by an Earth-origin Mars mission saves launch capacity, launch cost, and risk.

### 8.5 Settlements and population

Early stations are crewed outposts with rotating astronauts. A settlement becomes a place where people live permanently. The game tracks:

- **Habitability:** berths, privacy, recreation, medical care, and radiation protection.
- **Population:** rotating crew, permanent residents, and temporary tourists, each with different needs.
- **Workforce:** residents and crew available to operate ISRU, labs, construction, and services. A base with too few people cannot run all of its modules; the UI shows required versus available labor.
- **Morale and health:** long-duration missions, crowding, radiation dose, food quality, and mission length affect these. Low morale reduces productivity and can trigger events.
- **Growth:** permanent population grows when housing, life support, food, jobs, and safety allow newcomers to arrive and stay. Growth is driven by migration from Earth and, if a settlement is thriving, by natural population change at a slow abstracted rate. The player does not manage individual families.
- **Autonomy:** the weighted score described in Chapter 3. It measures how much the settlement's life support, food, propellant, power, manufacturing, health, and economy depend on Earth.

A settlement with a high Autonomy score can survive a missed resupply for a long time. It still needs imports for advanced electronics, medicine, and specialized equipment until the late game. "Self-sustaining" is a spectrum, and the UI should show which imports are still essential.

Tourists are a different population. They need comfortable accommodation, a safe experience, training, and a return ticket. A station can host four crew and also two tourists only if it has the berths, life support, and privacy; otherwise the tourists reduce crew morale. Tourism is a major mid-game revenue stream precisely because it uses existing infrastructure and reputation.

### 8.6 Logistics and automation

As the Program grows, manual selection of every launch and transfer becomes tedious. The game provides **standing logistics**:

- **Repeatable routes:** a vehicle or NPC contractor moves cargo or crew between two sites on a schedule, consuming propellant and paying operating costs. The Program sets a minimum stockpile and a maximum spend.
- **Automatic resupply:** a station can set desired levels for life support, spare parts, and propellant and automatically order replenishment if a vehicle is available.
- **Automatic propellant sales:** a depot can set a floor price and sell surplus propellant to NPC traffic up to a cap, with a notification for large sales.
- **Maintenance schedules:** modules consume spares; workshops produce or order replacements.
- **Automation policies:** routine, low-risk operations can be configured to proceed during warp; high-risk or irreversible operations cannot.

Automation should reduce clicking, not remove decisions. Every automated route has a visible cost, risk, and performance history. A route that fails too often is paused and flagged, and the player decides whether to repair, replace, or cancel it.

### 8.7 What makes a settlement a market

As settlements grow, they become internal customers and suppliers:

- Crew and residents need food, water, oxygen, medicine, and spare parts.
- A propellant depot sells to visiting spacecraft.
- A shipyard sells refit and repair services.
- A hotel sells berths to tourists.
- A lab sells research capacity and instrument time to Earth institutions.
- A greenhouse sells fresh food to other stations (at a premium).
- A surface base sells landing and handling services to visiting cargo landers.

The market model in Chapter 9 prices these services and goods. The critical design rule is that **settlements should have reasons to trade with each other and with Earth, and those reasons should emerge from distance, gravity, resources, and capability—not from arbitrary price tables attached to locations**.

---

## 9. Economy and finance

### 9.1 Currencies, reputation, and the score

Long Ascent tracks four persistent quantities:

| Quantity | Unit | Purpose |
| --- | --- | --- |
| **Funds** | M$ (millions of in-game dollars) | Pay for vehicles, propellant, staff, facilities, R&D, debt, insurance, and acquisitions. |
| **Research** | RP | Buy technologies and prototype projects. |
| **Reputation** | three 0–100 dimensions | Gate contracts, grants, tourism demand, and investor interest. |
| **Founder equity** | percentage of Program shares | Determines how much of the Program's success belongs to the founders after venture rounds. |

Reputation has three visible axes:

- **Reliability:** mission success, on-time delivery, and contract completion.
- **Safety:** incidents involving crew or tourists. A single serious incident can dominate this score for a long time.
- **Prestige:** firsts, scientific discoveries, unusual achievements, and public milestones. Prestige is what makes governments and tourists willing to pay a premium.

The Program's final **Legacy Score** combines the Colonization Index with founder ownership:

\[
\text{Legacy} = \text{Colonization Index} \times (0.5 + 0.5 \times \text{founder equity fraction}).
\]

The formula leaves room for a heavily investor-funded Program to win, while ensuring that selling 80% of the company is a real strategic choice rather than a free source of cash. The exact coefficients are a balance decision.

All other numbers—cash flow, mission costs, contract values—are in M$ unless stated. Fractional millions are allowed internally; the UI displays M$ to one decimal place. The finance ledger uses integer minor units so that repeated transactions can never drift due to floating point.

### 9.2 Where the money comes from

There are eight revenue families. Early chapters rely on the first four; later chapters add the rest.

| Revenue family | How it works | When it matters | Risk |
| --- | --- | --- | --- |
| **Satellite launches** | Launch a customer payload (or your own satellite) to a specified orbit and hand it over. Paid on orbit insertion and acceptance. | From Chapter I onward; the backbone of early cash flow. | Launch failure, missed orbit, late delivery. |
| **Government grants** | Fixed milestone payments, sometimes with an upfront mobilization tranche, for strategic achievements. | Especially Chapters I–IV; some later settlement challenges. | Non-dilutive but conditional; reputation loss if milestones are missed. |
| **Venture capital** | Sell new shares to outside investors for cash and, occasionally, technology or launch access. | Accelerating growth or surviving a cash gap. | Dilution, milestone covenants, and reduced Legacy Score. |
| **Tourism** | Sell short stays or flights to NPC tourists through a broker. Price and demand depend on destination, safety, comfort, and Prestige. | After the station has comfortable habitation and a good safety record. | A safety incident can collapse demand; tourists need life support and return capability. |
| **Lunar, Mars, and asteroid mining** | Produce water, propellant, oxygen, and structural materials from local resources. Sell locally or consume internally. | After ISRU and a depot exist. | Capital-intensive; prices fall if flooded; production depends on power and maintenance. |
| **Commercial services** | Cargo delivery, crew rotation, station hosting, research lab time, communications/navigation services, orbital propellant sales, refit and repair. | Mid-game and beyond; recurring and contract-based. | Reputation, deadlines, and fixed operating costs. |
| **Settlement economies** | The internal market of a growing settlement: residents and visiting traffic buy food, fuel, spares, lodging, and services. Local industry exports surplus. | Late game; the path to autonomy. | Population growth and life support are slow; capital needs are large. |
| **Prizes and one-time awards** | Science prizes, first-to-do-X awards, and political incentives. | Periodic, not a core loop. | Missed if another milestone is completed first; treated as flavor and bonus. |

The economy is **not** balanced around selling an infinitely demanded commodity to an NPC. It is balanced around reducing the cost of your own ambitions and selling services with limited demand. A lunar propellant plant is valuable even if it sells nothing, because it saves the cost and risk of launching the same propellant from Earth.

### 9.3 Where the money goes

| Cost | Nature | Notes |
| --- | --- | --- |
| **Vehicle manufacturing** | Capital, per unit or stage | Depends on dry mass, engines, technology, human rating, reuse hardware, and learning curve. |
| **Propellant** | Per kilogram | Earth RP-1/LOX is cheap but lift is expensive; lunar and Mars propellant require ISRU capital and power. |
| **Launch operations** | Per launch | Range fees, mission control, tracking, recovery fleets, pad leases. |
| **Payload and equipment kits** | Per mission | Heat shields, landing legs, life support, rovers, power packs, instruments. |
| **Facilities and upgrades** | Capital | Pads, factories, test stands, R&D labs, orbital assembly gantries, surface landing pads. |
| **Astronaut corps** | Recurring | Salaries, training, medical care, life support consumables. Tourists add temporary costs. |
| **Station and base operations** | Recurring | Lease or depreciation, maintenance, spares, power, life support, crew rotations. |
| **Research and prototypes** | Capital and recurring | Technology unlocks, engine test campaigns, human-rating programs. |
| **Interest and financing fees** | Recurring | Loans; venture rounds have no interest but dilute. |
| **Insurance** | Per mission or per year | Premiums quoted from risk and value; required by some customers. |

One launch of an 8-tonne payload to LEO has a full cost of roughly M$ 40–60 at the start of the game, which is M$ 5–7.5 million per tonne—$5,000–7,500 per kilogram of delivered payload—before the payload's own cost and any mission-specific equipment or life support. This is why a kilogram produced on the Moon is strategically valuable: it does not have to climb Earth's gravity well.

### 9.4 The market model

At a set of **market sites**—LEO, lunar orbit, the lunar south pole, Mars orbit, the Mars surface, Ceres, and later others—the NPC economy offers to buy and sell a small set of bulk resources. The Program can hold inventory at a site only if it has a physical presence there: a station, depot, landed vehicle, or licensed storage.

Commodities:

- water;
- liquid oxygen (LOX);
- liquid hydrogen (LH2);
- liquid methane (CH4);
- RP-1;
- inert gas propellant for electric thrusters;
- food;
- spare parts;
- structural materials.

Life-support oxygen is normally drawn from the LOX supply; water is tracked separately. Food and spares are consumed and cannot be created without the relevant industry.

**Price formation.** Each site and resource has a reference stock level, a reference price, a price elasticity, and a replenishment rate. The bid and ask prices move with the site's stock:

\[
P_{\text{mid}} = P_{\text{ref}} \left( \frac{S_{\text{ref}}}{S} \right)^{\alpha}
\]

where \(S\) is the site's current stock and \(\alpha\) is typically 0.2–0.5. The Program sells at the bid and buys at the ask; the spread compensates the NPC market maker. Daily consumption and NPC supply move the stock back toward its reference level. A large delivery pushes the local price down, and a large purchase pushes it up. The effect persists long enough that flooding a market is visible and unprofitable.

The reference price at each site is anchored to its cheapest realistic alternative:

- at Earth, the local industrial price;
- in LEO, the Earth-to-orbit import price;
- at a lunar site, local production cost plus local delivery, capped by the cost of importing from Earth;
- at Mars, local production cost or the cost of pre-positioning from Earth, whichever is lower.

This makes the price system get out of the way. A player does not need to memorize a price table. They need to know what it costs to make something locally and what it costs to bring it from elsewhere, and the market shows the margin.

**Example reference prices in the starting economy (M$ per tonne; design targets):**

| Site | LOX | CH4 | LH2 | Water | Food | Spares |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Earth launch market (buy) | 0.3 | 0.8 | 4.0 | 0.1 | 5 | 50 |
| LEO market (buy) | 6 | 8 | 20 | 6 | 25 | 100 |
| Lunar orbit (buy) | 4 | — | 12 | 4 | 35 | 160 |
| Mars surface (buy) | 2 | 3 | — | 2 | 45 | 220 |

The lunar-orbit and Mars prices are not promises; they are midpoint targets that move with local production. The important comparison is always "make or import?" The Program's own vehicles can consume propellant from its own depots at transfer cost, receiving the benefit as cost avoidance rather than as revenue.

When the Program has physical access at a site, it can place standing orders: buy up to a ceiling price or sell above a floor price, with a maximum quantity. Standing orders are executed by the server, logged, and visible to all members. They are a convenience for routine trade, not a high-frequency trading game.

**NPC demand and external customers.** Launch customers, tourists, and government agencies are generated separately from commodity markets. A strong safety record attracts more tourists; a high Prestige score attracts more prestigious (and better-paying) contracts. Demand is not a simple multiplier toward infinity; each market has a finite number of customers per game-time period, and the Program's share depends on price, reputation, capacity, and delivery record.

### 9.5 Contracts

A contract is a binding agreement with an NPC customer. It specifies a deliverable, a deadline, payment milestones, acceptance criteria, and penalties. Contracts are offered on a rolling basis by a **Contract Director** model that makes sure the Program always has a plausible path forward.

**Contract kinds**

- **Launch service:** deliver a customer satellite or cargo to an orbit, site, or vehicle. The customer may supply the payload or require the Program to design it.
- **Crew and cargo services:** carry crew, supplies, or equipment to a site and sometimes return.
- **Infrastructure service:** host a payload on a station, provide station berths, supply power, or operate a lab.
- **Tourism:** individual tourists or groups book a stay or flight.
- **Survey and science:** deliver an instrument, collect samples, map a site, or return data.
- **Delivery of Program-designed goods:** supply a customer with local propellant, water, food, or manufactured goods at a specified site.
- **Overflow launch capacity:** early lock-in customers who fill otherwise valuable launch slots and pay on delivery.

**Contract anatomy**

- customer and reputation requirements;
- deliverable mass, volume, crew, orbit, or site;
- launch window and deadline;
- acceptance criteria (orbit accuracy, site precision, payload condition);
- payment schedule (signing, launch, delivery, acceptance);
- penalties for late delivery or failure;
- required insurance or certifications;
- limited negotiation: price can trade against schedule, payment terms, or liability.

**Paying for risk.** A contract usually offers an upfront signing payment of 10–30% of the total value. This helps the Program finance the launch but creates a liability if the mission fails. Cargo and satellite launch contracts usually pay the balance after verified orbit insertion; tourism pays after a safe return; construction contracts pay on commissioning. A player can accept a lower price for faster payment, which is useful when cash is tight.

**Example early- and mid-game contracts (design starting points):**

| Contract | Requirement | Term | Value | Notes |
| --- | --- | ---: | ---: | --- |
| LEO rideshare | 1.2 t satellite, 550 km sun-synchronous orbit | 90 days | M$ 30–45 | 25% upfront; orbit accuracy bonus. |
| Station crew rotation | 2 crew to an NPC LEO station and return | 180 days | M$ 40–65 | Safety and schedule penalties. |
| Lunar robotic lander | 500 kg payload to a named polar site | 240 days | M$ 110–180 | Milestone payments on landing and data delivery. |
| Lunar cargo delivery | 2 t cargo to a lunar surface site | 240 days | M$ 150–230 | Customer provides cargo; Program provides lander and service. |
| Lunar propellant supply | 20 t LOX at a lunar-orbit depot | 365 days | Market price minus delivery | Recurring option; paid per tonne accepted. |
| Mars cargo pre-position | 3 t cargo to Mars surface | Next window | M$ 400–800 | Window-dependent; failure risks reputation. |
| Mars crewed expedition | 4 crew to Mars surface and safe return | Multi-year | M$ 2,000–5,000 | Government grant and political backing; huge reputational stakes. |

Numbers above are rough starting points; the economic simulation and playtest will set the final values. The structural point is that payment is tied to verifiable outcomes and that customer requirements interact with vehicle design, mission architecture, insurance, and cash flow.

The Program can usually hold two or three active contracts at the start, with more slots unlocked by facilities and reputation. A member with the Financier role can accept or reject offers. Declining a contract has no penalty; accepting and failing it does.

### 9.6 Government grants

Grants are the most attractive early source of money and the most demanding. They are non-dilutive (no shares are sold), but they are milestone-based, restricted in purpose, and reputation-dependent.

**How a grant works**

1. A grant program appears when the Program's capability and Prestige meet its eligibility threshold. Examples: "Lunar Ice Demonstration," "Mars Sample Return," "Permanent Settlement Challenge."
2. The Program applies. The application does not require typing an essay; the UI verifies eligibility and explains what the Program must commit to.
3. If accepted, the grant defines milestones, evidence requirements, a schedule, and a payment ceiling. Some grants pay an upfront mobilization tranche; most pay on verified milestones.
4. When the Program completes a milestone, the server verifies it, releases the payment, and updates the grant state. Evidence can include a site operation, a delivered sample, a measured production rate, or a sustained population.
5. Grants have deadlines. A missed deadline may be extended once at a cost in Prestige, or the remaining payments may be canceled. Unspent money already paid is not usually clawed back unless the Program abandons the grant entirely.
6. A Program can usually hold only one or two grants from the same agency at once, and each grant is available only once per Program.

**Why grants are not free money**

- Eligibility is tied to actual capabilities. You cannot receive the Mars grant before you can reach Mars.
- The payment ceiling is lower than the realistic cost of the program. A lunar demonstration grant might pay M$ 180 against M$ 300 of actual mission cost; the rest must come from revenue, investors, or internal savings.
- Milestones consume equipment, vehicles, and crew time that could earn revenue elsewhere.
- Failure to deliver damages Prestige and Reliability, making future grants harder to obtain.
- Government agencies care about safety and public benefit. A high Safety score and scientific output raise the ceiling; a scandal lowers it.

**Example grant ladder (starting values):**

| Grant | Eligibility | Milestones | Ceiling |
| --- | --- | --- | ---: |
| **Meridian Development Grant** | Program founding | First orbital launch; first commercial satellite delivery; first crewed orbital flight; first station core placed in LEO | M$ 80 |
| **Meridian Station Operations Grant** | First station core in LEO | Station occupied 14 days; 30 days; first paying tourist; first orbital propellant transfer; positive quarterly cash flow | M$ 120 |
| **Lunar Ice Demonstration** | Prestige 25, a lunar lander design, Polar site surveyed | Robotic polar landing; extract 500 kg water; produce 100 kg propellant; 14-day crewed stay | M$ 180 |
| **Cislunar Logistics Challenge** | Crewed lunar orbit or surface, a propellant depot in lunar orbit | Deliver 10 t propellant to lunar orbit; refuel a spacecraft there; deliver 50 t cumulatively | M$ 350 |
| **Mars Sample Return** | Mars orbit insert achieved, robotic lander with ascent stage | Acquire a surface sample; launch it to Mars orbit; return it to Earth | M$ 600 |
| **Mars Surface Expedition** | Mars sample return complete, human-rated Mars transit and lander | Landing; 30 sols; return; four crew home | M$ 2,800 |
| **Permanent Settlement Challenge** | Three settlements started, Autonomy 40+ | Reach 100 permanent residents; 60% life-support closure; local propellant export | M$ 1,500 |

The grant payments are intended to be a meaningful fraction—roughly one-third to two-thirds—of the cost of the associated program, not a full subsidy. The rest is the Program's problem, which is the game.

### 9.7 Venture capital

When grants, contracts, and cash flow are insufficient, the Program can raise equity. Venture capital is fast, flexible, and expensive in the long run.

**The process**

1. The Financier opens a funding round. The server computes the Program's valuation range and generates two or three term sheets from different investor archetypes.
2. Each term sheet offers an amount of cash for a percentage of post-money equity, and may include milestones, reporting requirements, board representation, or strategic benefits.
3. The Program Director accepts one offer (or walks away). New shares are issued, cash arrives, and the cap table updates.
4. Investors have expectations. If the Program misses the milestones in the term sheet, the next round is priced down or unavailable until the Program recovers. Early investors may gain protective provisions, modeled as restrictions on major asset sales or Program dissolution rather than moment-to-moment control.
5. Investors can be bought out later by paying their liquidation preference or an agreed return, which restores founder ownership at a cash cost.

**Valuation**

For an early-stage Program, valuation is a blend of:

- cash and hard assets at replacement cost;
- annualized revenue multiplied by a sector multiple;
- contracted backlog, risk-adjusted;
- technology and intellectual property value;
- reputation and track record;
- less debt.

A pre-revenue Program with no contracts is valued mostly on assets and technology, which is a weak position for the founders. A Program with proven lunar ISRU, recurring contracts, and high Prestige can raise much more on better terms. Market sentiment is a global background variable: a boom makes capital cheap; a downturn makes investors cautious. This gives the timing of a raise real importance.

**Illustrative round:** a Program with M$ 150 in risk-adjusted assets, M$ 80 in annualized revenue, and M$ 200 in backlog might be valued at M$ 500–700 pre-money. A M$ 100 investment at M$ 600 pre-money buys

\[
100 / (600 + 100) \approx 14.3\%
\]

of the post-money company. If the founders later sell more, future rounds dilute both founders and earlier investors.

**Why raise?** A round can fund a Mars expedition years before contracts would pay for it, and speed can compound: the first Program to demonstrate a capability gets the best grant and the most Prestige. **Why not?** Equity is permanent. The Legacy Score penalizes dilution, and investors may restrict the Program's freedom. A Program that finances a Mars program entirely from lunar propellant revenue may grow slower but finishes with a much higher founder share.

### 9.8 Debt, insurance, and risk transfer

- **Loans.** Banks lend against contracted backlog, assets, or the Program's credit history. A typical loan has a fixed term, an interest rate higher than the grant cost but lower than equity, and a covenant that restricts distributions while it is outstanding. A player can use debt to bridge a launch campaign without dilution. If payments are missed, the bank can seize collateral and the Program's reputation suffers.
- **Launch insurance.** Commercial customers often require insurance for their payload. The premium is based on the vehicle's estimated reliability and the customer's payload value. The Program can also insure its own missions. A payout covers the insured value, not the full strategic loss, and repeated claims raise future premiums.
- **Abort and recovery options.** Escape systems, backup engines, and recovery ships cost money before launch but reduce the financial and human cost of failure. The mission planner compares the cost of protection with the expected loss.
- **Reserves.** The finance screen requires a cash reserve target. The server warns when cash, life support, or propellant reserves fall below policy. A Program that ignores these warnings is not prevented from launching, but it is choosing the risk.

### 9.9 Financial management and cash flow

The Finance screen is a management dashboard, not an accounting exam:

- cash on hand, monthly burn, and runway;
- a rolling cash-flow forecast for the next 12 game months, including launch slots, build orders, payroll, and debt service;
- committed vs. uncommitted contract backlog;
- grant milestones due and receivable;
- a cap table showing founder ownership, investor ownership, and liquidation preferences;
- a 12-month income statement and balance sheet in summarized form;
- a list of upcoming obligations and the consequences of missing them.

Time advances only while someone is online, so the finance simulation never runs in the background while players sleep. A monthly financial close occurs as game time passes; it produces a report and alerts when a covenant or reserve target is breached. Players can set a "stop at low cash" event so that the clock pauses before a preventable default.

### 9.10 Progression economics and anti-exploit rules

The economy should produce a feeling of increasing capability, not just bigger numbers. Three broad phases:

| Phase | Typical revenue | Typical costs | What makes it work |
| --- | --- | --- | --- |
| **Bootstrap (ground and LEO)** | M$ 30–80 per satellite launch; M$ 3–6 per tourist; early grant tranches | Vehicles M$ 20–60; modules M$ 10–40; base upgrades M$ 10–80; operations M$ 2–8 per month | Cheap access, reputation, a reusable or reliable small launcher, and grant milestones. |
| **Cislunar** | M$ 100–400 per lunar cargo/crew mission; propellant sales; tourism premiums | Landers and stations M$ 200–500; operations M$ 8–20 per month | Lunar ISRU lowers the cost of every subsequent mission; refueling unlocks reuse. |
| **Interplanetary** | M$ 500–5,000 per Mars program element; large grants; investor rounds; settlement services | Campaigns M$ 2,000–8,000; operations M$ 30–100 per month | Pre-positioning, local propellant, autonomous logistics, and financial scale. |

These are order-of-magnitude starting points, not promises. The economy will be tuned so that a competent, reasonably risk-averse Program can progress without a guide, while a reckless one can fail.

**Hard anti-exploit rules**

- **One physical world.** Resources and cargo must be moved by vehicles; the server does not allow abstract teleportation of goods, even between sites owned by the Program.
- **Mass and money conservation.** Transfers conserve mass except for explicitly modeled losses; every money movement is a double-entry ledger transaction. Accounts cannot go negative unless a deliberate distress state is entered.
- **No self-dealing.** Internal transfers between sites or vehicles do not create revenue. Revenue only comes from external customers, grants, investors, insurance payouts, or leases to NPCs.
- **Finite demand.** Customers, tourists, grant funds, and market depth are finite. Flooding a market lowers its price; adding capacity without customers loses money.
- **Costs are real.** Propellant, salaries, leases, maintenance, and debt service are charged even while warping. There is no "wait for free" loop.
- **Server-side pricing and validation.** The client can preview a trade but never sets a price, receives a reward, or alters cash. Every contract condition is checked against authoritative state.
- **No relog farming.** Grants and one-time awards are keyed to Program and milestone IDs. Insurance claims, contract payments, and market restocks cannot be duplicated by reconnecting.
- **Dilution is permanent.** A venture round cannot be undone by reloading; the cap table is part of the saved state.
- **Scarcity creates strategy.** A player cannot manufacture arbitrary reputation or research by repeating trivial actions; each source has diminishing returns or a cap.

The economy should be understandable without a spreadsheet. If a transaction is not explainable in one sentence—"We bought methane on Mars because importing it costs more"—the UI should show the sentence before the player commits.

---

## 10. Research, technology, and astronauts

### 10.1 Research

Research is the capability tree, not a part catalog. RP is earned from:

- laboratories on stations and bases, staffed by scientists;
- science instruments and completed survey missions;
- returned samples and new site discoveries;
- small amounts from first-time achievements.

RP funds **technology projects**. Each project has a cost in RP and, for advanced capabilities, a prototype test campaign that consumes money, hardware, and time. Research continues while the Program is active; like everything else, it stops when no one is online.

Research is deliberately not a race. A Program can reach the Moon or Mars with a range of technology levels; better technology changes cost, mass, reliability, and what is economically viable, not whether a destination is accessible at all.

### 10.2 Technology domains

The tree has six domains with roughly 30–40 nodes at launch:

| Domain | Representative unlocks |
| --- | --- |
| **Propulsion** | methalox staged combustion; full-flow engines; hydrolox stages; reusable booster recovery; solid boosters; nuclear thermal; electric propulsion; advanced RCS. |
| **Orbital operations** | better docking computers; cryogenic transfer pumps; active zero-boiloff cooling; large-port propellant transfer; orbital assembly; reusable tugs; long-duration station-keeping. |
| **Surface operations** | lunar and Mars landing kits; reusable landers; surface power; dust mitigation; rovers; in-situ landing pads; heavier surface launch. |
| **Resources** | ice extraction; water electrolysis; Sabatier; regolith electrolysis; metallurgy; parts fabrication; greenhouse food production; asteroid processing. |
| **Habitation and life** | closed-loop water and air; radiation shielding; bioregenerative food; improved medical care; artificial gravity (large rotating stations, late game); tourist comfort. |
| **Reliability and economics** | health monitoring; engine-out tolerance; human rating; standardized ports; manufacturing learning; better insurance terms; automated logistics. |

Each node should do at least one of the following:

- unlock a new engine or module that changes a real trade-off;
- improve a number that matters (reliability, closure, boiloff, manufacturing cost);
- open a new mission type or destination.

### 10.3 Flight heritage and reliability

Technology unlocks a capability; **flight heritage** makes it dependable.

- New engines have a baseline reliability based on complexity. Every successful flight of that engine family and design improves the Program's confidence and reduces the failure rate slightly, with diminishing returns.
- A component that has flown many times can be certified for less insurance and for human rating.
- A catastrophic failure resets confidence in that design and may require a test campaign before crewed use.
- A **test flight** consumes a vehicle but no mission payload and gives reliability information. It is often the cheapest way to make a new human-rated vehicle safe enough for crew.

This system makes "heritage" a strategic asset. A Program that flies the same reliable two-stage rocket for years has a cost and safety advantage over one that continually chases the newest engine.

### 10.4 Astronauts

Astronauts are named NPC employees with roles, skills, experience, health, and morale. They are not players, and they do not make decisions for the Program. They matter because crewed spaceflight is how a Program earns Prestige, performs complex operations, and eventually populates settlements.

**Roles**

- **Pilots** improve manual flight and docking outcomes, especially in degraded or assisted modes.
- **Engineers** improve repairs, ISRU efficiency, and maintenance.
- **Scientists** generate RP from labs and field work.
- **Medics** improve crew health and handle medical events.
- **Generalists / station crew** operate habitats, serve tourists, and fill staffing gaps.

**Attributes**

- skill level and experience;
- health and cumulative radiation dose;
- morale (affected by mission length, crowding, food, recreation, safety, and leadership);
- specializations and training;
- salary;
- current assignment.

Crew definitions are light enough to manage at scale. A station with 200 residents does not require 200 fully modeled individuals; it has a small set of notable astronauts and aggregated resident population. Individuals are modeled when they are on a mission, at a small outpost, or part of the Program's leadership. Large populations use aggregated health and morale figures.

**Crew life cycle:** recruit → train → assign → fly → rest/recover → retire. Longer missions and radiation exposure increase risk and reduce future availability. High morale and good medical care reduce the chance of incidents. The loss of a crew is a significant event that affects Safety, Prestige, and the Program's story, and the game treats it with gravity.

---

## 11. Interface, onboarding, and audio

### 11.1 Interface principles

- **Two audiences, two surfaces.** The 3D viewport is for flight, docking, and spatial understanding. The management UI is for reading, comparing, and deciding. Do not force data tables into a 3D scene, and do not turn flight into a spreadsheet.
- **Progressive disclosure.** A new player sees a checklist and one destination. Advanced controls (low-thrust arcs, plane-change planning, detailed mass budgets, financial statements) appear only when relevant or when the player opens an "advanced" tab.
- **Every number has a sentence.** Hovering a delta-v, a price, a reliability figure, or a reserve shows what it means and what it depends on. A trade screen explains why a price moved.
- **The server is always visible about time.** A persistent strip shows Program date, effective warp, who is holding time, active flight rooms, and the next event. It is impossible to be surprised by a warp stop.
- **Undo is impossible; preview is mandatory.** Anything that spends money or commits hardware has a summary panel with a confirm step. Simulation mode is one click away.
- **The flight view is also accessible as a map.** A player who cannot use the 3D camera can still plan and execute a mission through the orbital map and numeric controls.

### 11.2 Primary screens

| Screen | Purpose | Key elements |
| --- | --- | --- |
| **Program Dashboard** | "What needs my attention now?" | Cash, runway, calendar, active missions, upcoming events, alerts, member presence, time-warp controls. |
| **Orbital Map** | Navigate and command the solar system | Bodies, orbits, vehicles, stations, sites, predicted trajectories, transfer windows, “warp to next event,” selection inspector. |
| **Flight View** | Fly and watch a specific vehicle | 3D scene, navball, delta-v by stage, target markers, docking HUD, engine controls, flight-room seats. |
| **Design Bureau** | Create vehicles and facility modules | Requirement form, generated performance card, stage table, mass budget, cost, reliability, 3D reveal, variants, test in Simulation mode. |
| **Mission Planner** | Compose a mission | Objective, manifest, architecture template, launch window/porkchop, route legs, delta-v and resource budget, schedule, reliability, commit. |
| **Stations & Sites** | Operate infrastructure | Module list, layout, power/life support balance, storage, ISRU and production queues, crew and population, logistics automation, service prices. |
| **Finance** | Manage money and ownership | Cash flow, monthly report, loans, insurance, grants, cap table, fundraising, forecast, runway alerts. |
| **Contracts & Markets** | Revenue and trade | Available contracts, active obligations, grant milestones, market prices, standing orders, inventory by site. |
| **Research** | Capability development | Tech tree, active projects, prototype campaigns, lab allocation, completed science. |
| **Astronauts** | People | Roster, roles, health, morale, radiation dose, assignments, training, recruiting. |
| **Program** | Group administration | Members, roles, permissions, invitations, shared blueprints, mission log, chat, director controls. |
| **Encyclopedia / Help** | Learning and reference | Delta-v map, orbital mechanics explainers, engine and resource tables, tutorial and flight school. |

The Design Bureau and Mission Planner are the screens that make or break the game. They must be fast enough for iterative play: changing a stage count should regenerate the design in well under a second, and the player should be able to see the effect on cost, mass, and reliability without changing screens.

### 11.3 Flight HUD

The flight HUD contains:

- navball or equivalent attitude and vector display, with SAS mode;
- current body, altitude, apoapsis/periapsis, eccentricity, and orbital period;
- maneuver node contents and burn countdown;
- remaining delta-v per stage, propellant by tank, mass, acceleration, and TWR;
- crew, life support reserve, and power;
- target range, closing rate, and docking alignment;
- time-warp state, current flight-room seats, and the attention-event banner;
- a 3D target marker and a docking port marker.

The HUD must be usable at a glance and in the last thirty seconds of a docking approach. Numeric readouts are always available; failure does not depend on spotting a tiny icon. Colors have redundant labels or shapes for color-blind players.

### 11.4 Onboarding and learning

The first hour is guided by a mentor layer and a checklist, not a forced tutorial campaign:

1. Read the dashboard, accept the Meridian Development Grant, and tour Meridian Base.
2. Design a simple uncrewed launch vehicle with the integrated designer and launch a first satellite into LEO.
3. Complete the first commercial launch contract and use the revenue to begin expanding the base.
4. Design a crewed capsule and fly two astronauts to LEO and back.
5. Launch the first station core into LEO, then accept the Meridian Station Operations Grant.
6. Dock a habitation module to the station, add life support and power, and host the first tourist.
7. Learn to plan a transfer, warp to a maneuver, and execute a burn.
8. Unlock a small lunar probe brief and learn how ISRU will eventually close the loop.

The tutorial missions are real missions in the Program, not a separate sandbox. They pay grant money, and the generated hardware persists. The player can skip any tutorial step if they already know what they are doing.

An in-game **Flight School** provides repeatable, no-consequence simulations for docking, orbital rendezvous, landing, and manual burns. It uses the same core simulation and can be launched from Help at any time. Videos are not required; the tutorials are interactive and can be practiced.

An in-game encyclopedia explains delta-v, orbits, staging, TWR, maneuvers, docking, ISRU, and the economy in plain language with diagrams. It is linked from UI labels with a consistent help iconography.

### 11.5 Accessibility

- Full keyboard navigation of the management UI; remappable flight keys and gamepad support.
- UI scale, high-contrast themes, color-blind palettes, and redundant shape/label encoding.
- Screen-reader support for the DOM management UI, with accessible tables and form labels. The 3D flight view provides a text/map alternative for critical events.
- Adjustable time-warp rates and attention lead times. A member who is reading a prompt is never forced to act within a real-time shot clock unless they chose a competitive difficulty.
- A "reduce motion" option that limits camera shake, fast cutscenes, and warp visuals.
- Assist options: automatic burn execution, docking assist, landing autopilot, stronger stability control, and an audio-only docking cue.
- Tutorial and encyclopedia text in the player's chosen language; content-versioned strings.

### 11.6 Art direction

The visual style is **grounded, optimistic, and engineered**:

- clean white and warm-gray spacecraft modules with exposed structure, insulation gold, and colored propellant bands;
- tactile, readable stations: solar arrays, radiators, trusses, docking ports, and windows that show scale;
- planets rendered with real light and shadow, but not photorealistic to the point of dullness;
- a restrained UI palette: dark slate surfaces, off-white cards, teal for the Program, amber for warnings, red only for genuine hazards;
- typography that resembles technical documentation without becoming a joke; large numeric readouts in the HUD.

The campaign starts in Earth orbit, with the blue limb of Earth as the constant backdrop to early missions. The Moon should feel stark and close. Mars should feel like a place worth reaching rather than a reskinned Moon. Procedural terrain and station bases should give each site a recognizable silhouette.

### 11.7 Audio

Audio is generative and event-driven, with no large music files:

- an ambient score that adapts to context: planning, launch, quiet cruise, docking tension, surface work, and colony life;
- RCS thruster hiss, docking latches, engine ignition and cutoff, structural creaks, alarms, and UI tones;
- radio-style callouts and text-to-speech-style mission chatter are optional and subtitled;
- crew and tourist voices are not recorded dialogue; they are short synthesized or text callouts with character, not a narrative campaign.

The existing Aether Drift prototype already demonstrates procedural Web Audio synthesis; the game should reuse that approach for adaptive musical layers and spatialized 3D sound. Sound must be off by default until a user gesture, and every audio cue should have a visual counterpart.

---

## 12. Content, balance, and scope

### 12.1 Launch content

Launch content should be a complete arc, not a demo of every future system.

| Category | Launch target |
| --- | --- |
| Destinations | Earth orbit, the Moon, Mars; Ceres and Vesta as the first belt destinations. |
| Sites | At least 3 lunar sites, 3 Mars sites, 2 belt sites; Meridian Base and its launch pad. |
| Vehicle engine families | All chemical families and RCS at launch (kerolox, methalox, hydrolox, hypergolic, solid boosters); nuclear thermal and electric propulsion are should-have additions. |
| Facility modules | 20–30 functional modules across power, life support, habitation, labs, ISRU, storage, ports, workshops, tourism, medical, construction, and Earth launch-base facilities. |
| Technology nodes | 30–40 across the six domains. |
| Contracts and grants | 40–60 contract templates and 10–15 grant programs with milestone chains. |
| Resource recipes | 8–12 ISRU and life-support recipes. |
| Campaign | Chapters I–V, Solar Charter endgame, and endless mode. |
| Multiplayer | 1–8 members, roles, permissions, shared clock, warp consensus, voice integration optional. |
| Modes | Campaign, Assisted, Sandbox, Simulation, plus Flight School scenarios. |

The exact number of sites and templates can change. What must be present at launch is a coherent route from a ground-side launch base to an orbital station, then to a self-sustaining multi-body presence, with functional docking, refueling, ISRU, finance, and cooperative time control.

### 12.2 Must, should, could

**Must ship for 1.0**

- server-authoritative multiplayer Programs for 1–8 members;
- shared clock and warp consensus with attention events;
- the Meridian Base ground complex, pad/hangar operations, base upgrades, and the ground-to-orbit launch campaign flow;
- specification-driven vehicle generator with launch vehicles, spacecraft, landers, and integrated missions;
- patched-conic orbital simulation, Lambert transfer planning, patched-conic SOI transitions, and event-driven multi-year time advancement;
- Earth orbit, the Moon, Mars, and the first belt (Ceres/Vesta) campaigns;
- docking, orbital refueling, ISRU, station/base construction, life support, and surface operations;
- contracts, grants, VC, tourism, satellite launches, lunar/Mars/asteroid mining, and a functioning commodity market;
- finance ledger, cap table, monthly reports, bankruptcy/distress handling;
- procedural WebGPU visuals for bodies, vehicles, stations, trajectories, and effects;
- onboarding, encyclopedia, accessible management UI, and flight school;
- dedicated native server, cloud persistence, accounts, and moderation tooling.

**Should ship for 1.0 if schedule allows**

- nuclear thermal and electric propulsion with automated low-thrust trajectory planning;
- insurance and loans;
- a full in-game simulation mode for any mission;
- advanced automation (standing routes, auto-resupply, auto-sell) and a production dashboard;
- photo mode, flight-report export, blueprint sharing;
- gamepad flight and full key remapping.

**Could ship after launch**

- gas giants and outer moons (Jupiter, Saturn, Titan, Europa, Enceladus);
- a cross-Program asynchronous Commons with shared markets and contracts;
- native client or mobile/touch client;
- user-authored scenarios and blueprints beyond share codes;
- competitive seasonal campaigns and shared leaderboards;
- artificial gravity, closed-loop bioregenerative habitats, and asteroid capture;
- deeper crew relationships and station interiors.

### 12.3 Content pipeline

Most content is data, not art:

- **Body, site, resource, engine, technology, module, contract, grant, and recipe definitions** live in versioned text data files (JSON or a compact schema) validated at build time. The server and client share the same definitions.
- **3D models are generated from code** using procedural primitives. Adding a new engine family means adding its parameters and a mesh recipe, not commissioning a unique asset.
- **WGSL shaders** are embedded into the WASM binary by a build tool, as in the existing prototype.
- **UI strings and localization** are separate from simulation data. Content packs can be localized without recompiling the core.
- **Contract and grant templates** are data plus scripts in a restricted, deterministic expression language. They can check game state, but cannot perform arbitrary I/O or network access.
- **Content validation** runs in CI: every technology is reachable, every contract has a valid deliverable, every grant milestone is testable, and every recipe has a source and sink.

This pipeline keeps the download small and makes the game easy to expand. It also keeps the server authoritative: clients receive definitions from a versioned content hash and render them locally.

### 12.4 Balance process

Balance is not done by intuition alone. A reference campaign simulation runs headless with scripted Program strategies:

- **Bootstrapper:** takes small contracts, avoids debt, builds slowly.
- **Growth:** raises venture capital, pursues grants, accepts more risk.
- **Industrialist:** invests early in ISRU and local production.
- **Reckless:** minimizes cost and reliability, accepts high failure risk.

Each strategy is run hundreds of times with random failure seeds and market conditions. Designers tune contract prices, grant ceilings, launch costs, ISRU output, and consumer demand until:

- no strategy is strictly dominant;
- the median bootstrapper reaches LEO operations without bankruptcy;
- a growth strategy can reach the Moon faster but ends with lower founder ownership;
- the industrialist catches up in the Mars phase;
- a reckless strategy succeeds often enough to be tempting and fails often enough to be a story;
- there are no soft locks: every Program that is not bankrupt has at least one route to revenue.

Key playtest metrics:

- time to first orbital launch,
- time to first crewed orbital flight,
- time to first orbital station,
- time to first docking,
- time to first lunar landing,
- time to first lunar propellant production,
- time to crewed Mars return,
- bankruptcy rate by chapter,
- fraction of sessions ending with a meaningful decision in the last 10 minutes,
- warp usage and warp-block frequency,
- quit points by screen and event,
- time spent idle or unable to act,
- percentage of contracts accepted vs. declined,
- economy concentration (one revenue source dominating).

### 12.5 Telemetry

Telemetry is opt-in and privacy-respecting. The server records aggregate game events needed for balance and operations:

- session start/end, Program size, chapter progress (no chat content);
- mission commits, failures, abort reasons, warp usage;
- UI funnel milestones and error events;
- server performance and tick timings;
- client crash reports and GPU capability classes.

No external analytics SDK should be allowed to read chat or account data. The client can query the player's own fine-grained event log through the UI. Data retention and deletion follow the service's privacy policy.

---

# Part II — Technical architecture

## 13. Technical goals and constraints

### 13.1 The hard requirements

| Requirement | Implementation consequence |
| --- | --- |
| **Runs in a current desktop browser** | No installer, no native plugin. The client is a web page plus a WebAssembly module. All game data comes from the network, not from files. |
| **C++** | The simulation, procedural generation, networking codec, and renderer are C++20. The UI shell and accessibility layer are TypeScript/HTML/CSS. |
| **WebGPU** | All 3D rendering, effects, and selected simulation visualization run through WebGPU. No WebGL fallback for the 3D view; the management UI remains usable without WebGPU. |
| **WebAssembly** | The authoritative game logic and client simulation run as WebAssembly. No JavaScript physics or gameplay logic. |
| **Native multiplayer** | Server-authoritative Programs, shared clock, roles, permissions, invitations, presence, and recovery are part of the first architecture. No peer-to-peer host or "single-player plus mod" design. |
| **Multi-threaded** | The server runs many Programs and flight rooms concurrently. The client uses WebAssembly threads for heavy work and WebGPU compute for GPU work. |
| **Time compression** | Event-driven orbital simulation, analytic coasting trajectories, and server-side warp with attention events. No 60 Hz simulation of every object at 100,000×. |
| **Procedural content** | Vehicles, stations, bodies, textures if any, and audio are generated from definitions and seeds. The server sends specifications, not meshes. |
| **Authoritative and fair** | The server owns Program state, random outcomes, pricing, and results. Clients send intents, not outcomes. |

### 13.2 Non-functional targets

These are targets to validate, not measured guarantees:

| Area | Target |
| --- | --- |
| Client frame rate | 60 fps at 1920×1080 on a recent integrated GPU at medium quality; 30 fps minimum on supported low-end hardware. |
| Main-thread budget | Server state application and game logic under 4–6 ms per frame; rendering command submission under 6 ms; largest procedural generation tasks on worker threads. |
| Download | Under 20 MB compressed for the initial web app and WASM, excluding cached content; no mandatory 3D assets. |
| Cold start | Interactive management UI within ~5 seconds on a desktop broadband connection; 3D ready shortly after. |
| Program load | Join a saved Program within ~3 seconds; a large Program with many assets within ~10 seconds. |
| Memory | Under 1.5 GB of browser memory in typical play; under 2.5 GB in the heaviest scenes. |
| Network | Under ~50 KB/s per active player during 1× flight, excluding voice; near-zero while planning or warped. |
| Server flight tick | Under 2 ms of CPU per active flight room per 60 Hz tick on a current x86-64 or ARM server core. |
| Server Program jump | A 1-game-year warp with dozens of coasting assets resolves in under ~150 ms of CPU, excluding database I/O. |
| Latency tolerance | Docking and manual flight remain playable with 150 ms RTT and reasonable jitter; 300 ms is degraded but possible. |
| Persistence | Strategic commands are durable; active flight state is checkpointed frequently enough that a crash loses at most a few seconds, and never corrupts the Program. |
| Membership | 1–8 members per Program at launch. The design accommodates larger Programs later without changing the core protocol. |

### 13.3 Browser realities that shape the architecture

- **WebAssembly threads require SharedArrayBuffer**, which requires cross-origin isolation (`COOP: same-origin` and `COEP: require-corp`) on the hosting origin. The production site controls its headers. Third-party hosts that cannot provide them are not supported for the threaded build. The game should detect this and either fail with a clear explanation or offer a single-threaded fallback where all features still work more slowly, using copy-based rather than shared-memory bridges.
- **The main thread must never block.** Browser input, rAF, and WebGPU command submission happen there. Any job that can take more than a few milliseconds goes to a worker thread or is chunked.
- **WebGPU device and adapter objects are not assumed to be usable from worker threads** in this design. WebGPU is owned by the main thread; worker threads prepare CPU data. This can be revisited with OffscreenCanvas only after a proven need.
- **The tab can be hidden or throttled.** `requestAnimationFrame` stops, but WebSocket traffic may continue. The server must not depend on client frame rate. The client should mark itself away after a period of hidden/no input, if the member allows it.
- **WebGPU can be unavailable or lost.** The client detects adapter/device failure and shows a clear recovery screen. Management screens can remain usable without the 3D scene, and a device-lost event must never corrupt Program state.
- **Network access is asynchronous and browser-managed.** There are no raw UDP sockets. The baseline transport is WebSocket over TLS (WSS); WebTransport datagrams may be added as an optimization when supported.
- **No local file persistence is required.** Programs live on the server. The client may cache static assets and blueprint previews but treats them as disposable.

### 13.4 Relationship to the existing Aether Drift prototype

The current workspace contains a working C++/WebGPU flight-through prototype. It provides several pieces worth keeping:

- Emscripten plus `emdawnwebgpu` integration and the raw WebGPU C API usage pattern;
- embedded WGSL shader pipeline and shader build tooling;
- procedural sky, planet, rings, ocean, material, and particle techniques;
- HDR scene target, MSAA, bloom chain, composite, tone mapping, and lens effects;
- a camera/frame-uniform architecture and Emscripten main loop;
- browser smoke tests driven through Chrome DevTools Protocol.

It does not provide the game itself. Missing and required:

- a deterministic orbital simulation and trajectory planner;
- any entity, asset, mission, economy, or persistence model;
- networking, accounts, server, shared time, and concurrency;
- WebAssembly threads and browser job management;
- a management UI and procedural rocket/station generation beyond the existing visual demos.

The practical approach is to fork or extract the renderer into `ascent-render`, keep the existing shader embedding and build techniques, and build the simulation core and server from scratch. The existing project's build script and CDP tests are useful references but should become multi-target CMake presets and a broader test suite.

### 13.5 Key architectural decisions

| Decision | Choice | Rationale |
| --- | --- | --- |
| Authority | Dedicated server; client prediction only for visuals/controls | Browser clients cannot be trusted; co-op needs one truth for time, money, and assets. |
| Client rendering | Main-thread WebGPU via C++ WASM | Matches the proven stack; avoids a risky early move to OffscreenCanvas and worker WebGPU. |
| Simulation style | Event-driven + analytic orbits + local 60 Hz flight rooms | Makes time warp, persistence, and server scale tractable. |
| Client heavy work | Emscripten pthreads job system | Keeps the main thread responsive and uses multi-core CPUs for generation/search. |
| Server concurrency | Actor-per-Program on a worker pool, thread-per-core sharding | Avoids locks in the simulation, scales with Programs, isolates failures. |
| Transport | Binary WSS baseline; WebTransport optional | Works in all target browsers with the least infrastructure risk. |
| Serialization | FlatBuffers for network/persistence, JSON for human-editable specs/content | Typed, versioned, efficient, and friendly to data-driven content. |
| Time | 64-bit microsecond game time | Exact ordering and deadlines over decades without floating-point drift; double seconds for orbital math. |
| Money | Integer minor units, double-entry ledger | Prevents drift and makes fraud/duplication bugs detectable. |

---

## 14. System overview

### 14.1 High-level topology

```text
                         +---------------------------------------------+
                         |              Browser client                 |
                         |                                             |
  HTML/CSS/TS  <-------> |  C++ WebAssembly                            |
  management UI          |    - WebGPU renderer                        |
  accessible tables      |    - local Program view + prediction        |
  forms and chat         |    - command codec                          |
                         |    - pthread job pool                       |
                         +----------------------+----------------------+
                                                | WSS (binary)
                                                | or optional WebTransport datagrams
                                                v
                         +---------------------------------------------+
                         |        Edge gateway / auth service          |
                         |   TLS termination, sessions, routing        |
                         +-----------+--------------------+------------+
                                     |                    |
                                     v                    v
                    +--------------------------+   +---------------------+
                    |     Game node(s)         |   |  Account/API/DB     |
                    |  Program actor runtime   |   |  invite service     |
                    |  flight room scheduler   |   +---------------------+
                    |  job pool                |
                    +------------+-------------+
                                 |
                                 v
                    +--------------------------+
                    |   PostgreSQL             |
                    |   snapshots + event log  |
                    |   ledger + accounts      |
                    +--------------------------+
```

A Program is processed by exactly one **Program actor** at a time on one game node. The actor owns all mutable Program state. Other threads never write that state directly; they send it commands or take immutable snapshots for read-only work. This single-writer rule is the backbone of thread safety.

The gateway handles authentication and routes a member's WebSocket to the node hosting their Program. The Program may be loaded lazily when its first member connects and unloaded after its last member disconnects. The database is the durable store.

### 14.2 Repository and library boundaries

A practical monorepo layout:

```text
/engine
  /core        shared, platform-neutral C++20 simulation library
    /math        vectors, quaternions, Kepler/Lambert, units
    /orbit       bodies, conics, SOI transitions, local dynamics
    /planner     mission routes, porkchop, burn planning
    /vehicle     spec, mass solver, cost, reliability
    /economy     ledger, markets, contracts, grants, VC, loans
    /industry    stations, modules, ISRU, life support, population
    /mission     mission state machine, events, command policies
    /protocol    FlatBuffers schemas, serialization, command validation
  /client      Wasm-only C++: renderer, input, client session, jobs
  /server      native C++: actors, transport, persistence, gateway logic
/web
  /app         TypeScript UI shell, HTML, CSS, web components
  /workers     optional JavaScript transport/codec workers
  /generated   generated bindings, shader embedding
/tools         build, schema generation, shader embedding, bots, load tests
/docs
/content       data definitions: bodies, sites, engines, techs, contracts
/tests
```

`engine/core` must compile with no browser, WebGPU, networking, or OS-specific code. It is tested natively and compiled twice: into the WASM client and into the native server. This single source of truth eliminates the "client says one delta-v, server says another" class of bugs.

The UI shell intentionally lives outside C++. Data-heavy forms, tables, accessibility APIs, and text rendering are expensive and fragile to build in raw WebGPU. The 3D view, flight input, procedural geometry, simulation, and protocol remain C++.

### 14.3 Authority and data flow

The server owns authoritative state. The client has a **Program view**—a read-only mirror sufficient to render UI and predict the local flight—but no code path that directly mutates it.

Typical command flow:

1. A member clicks "Order vehicle" in the Design Bureau.
2. The TS UI sends a typed command to the C++ client, which serializes it and sends it over the WebSocket.
3. The server checks authentication, Program membership, role permissions, and command shape.
4. The Program actor validates the command against authoritative state (funds, factory capacity, tech, blueprint hash, time).
5. If valid, the actor applies the result, writes an event and state mutation, and commits a durable transaction.
6. The server broadcasts an authoritative event/delta to all connected members; the originating client receives a command result with an idempotency ID.
7. Each client applies the event to its Program view. The UI re-renders; the renderer updates any affected meshes and objects.

Typical flight flow:

1. The client samples input at 30 Hz and sends compact flight input frames with sequence numbers.
2. The server's flight room applies inputs at a 60 Hz fixed tick, alongside a 60 Hz simulation of relative motion, attitude, and resource consumption.
3. The server sends flight snapshots at 20 Hz with the latest processed input sequence number and a server tick timestamp.
4. The client interpolates remote craft and reconciles its own locally predicted state against each snapshot.

Typical warp flow:

1. A client sends a time intent (or a pause).
2. The actor computes the effective rate and broadcasts it with reasons ("Maya is holding at 1× because she is docking").
3. The actor advances the Program through scheduled events to the next attention horizon using the event-driven simulator.
4. When the horizon is reached, the actor stops, produces an attention event, and broadcasts the new state.

### 14.4 The shared core's responsibilities

`ascent-core` owns:

- units, fixed game time, deterministic IDs, RNG interfaces;
- body and universe definitions;
- orbital state, Kepler propagation, SOI transitions, local docking dynamics;
- Lambert solver, transfer planning, burn-node planning, delta-v accounting;
- vehicle specs, generator, mass/cost/reliability model;
- mission segments and command policies;
- station, resource, production, life-support, ISRU, population simulation;
- finance ledger, contracts, grants, cap table, markets;
- serialization/deserialization of state and events;
- validation and invariants.

Server-only code owns:

- accounts and authentication;
- WebSocket transport and connection lifecycle;
- command authorization;
- actor scheduling and persistence transactions;
- rate limiting, moderation, and telemetry.

Client-only code owns:

- WebGPU device and rendering;
- input and camera;
- local prediction and interpolation;
- mesh generation and caching;
- client-side planning previews and simulation mode;
- the UI bridge.

### 14.5 State, commands, and events

The state model has three levels:

1. **Universe definition:** immutable content for a campaign (bodies, sites, engine families, baseline prices, starting technology). Versioned and hashed.
2. **Program state:** mutable strategic state (time, funds, assets, missions, contracts, research, market stocks, crew, etc.).
3. **Flight-room state:** transient, high-frequency state for a vehicle under manual control (position, velocity, attitude, throttle, input queues, tick counter). It is checkpointed into Program state at safe points.

Commands are validated intentions (e.g., `DesignVehicle`, `OrderVehicle`, `CommitMission`, `StartTransfer`, `SetTimeIntent`). Events are the authoritative records of what happened (e.g., `VehicleOrdered`, `MissionCommitted`, `BurnExecuted`, `DockingCaptured`, `PaymentSettled`). The event journal is both the persistence mechanism and the source of the client-facing updates and mission log.

Commands are idempotent by a client-generated command ID. A retried order cannot charge twice. Events carry a Program-local sequence number so clients can detect missing updates and request a resync.

---

## 15. Simulation core

### 15.1 Time

There are two time representations:

- **`GameTime`**: a signed 64-bit integer count of microseconds since the campaign epoch. Used for all authoritative event ordering, deadlines, and persistence. Operations advance in exact boundaries.
- **Simulation seconds**: a `double` representing seconds relative to a chosen epoch or segment start, used for orbital and local dynamics. Double precision is sufficient for the 2030s–2100s and is much simpler for transcendental orbital math.

The Program clock is game time and moves only while at least one member is connected, time is not paused, and no decision gate stops it. At 1×, the actor advances in fixed game-time quanta; active flight rooms tick at 1/60 s. The real-time scheduler decides **when** a quantum is processed, but the quantum boundary and its contents are deterministic given the prior state, commands, and RNG. At warp rates, the actor jumps between scheduled event, gate, and coarse-simulation boundaries instead of integrating every object continuously.

The event journal and snapshots record the resulting Program time and every event outcome. Recovery does not reconstruct elapsed wall-clock time. Tests and replay tools supply a deterministic time-advance schedule, so they never depend on how fast the original machine happened to be.

A single fixed ordering must be defined for simultaneous events. The scheduler sorts events by `(time, priority, sequence)`. This ordering is part of the simulation contract and must be stable across runs.

### 15.2 Orbital model

**Body tree.** The universe is a tree of bodies. The Sun is the root. Earth and Mars orbit the Sun; the Moon orbits Earth; Phobos and Deimos orbit Mars; outer moons orbit their planets. Each body stores its parent, gravitational parameter, radius, SOI radius, orbital elements, rotation, and surface parameters.

**Ephemerides.** A body's position and velocity at a given time are computed from its Keplerian elements via a universal-variable Kepler solver. Planet and moon elements include linear rates for the game's epoch range. The exact numerical precision needs only to be good enough for gameplay and consistent between server and client; all authoritative positions are computed on the server.

**Vessel motion.** A coasting vessel is represented by:

- the body whose SOI it is in;
- an orbital state (state vector or elements) at a reference time;
- a trajectory plan containing burns, coasts, and surface operations.

While in a body's SOI, the vessel follows a two-body conic around that body. Its position and velocity are evaluated analytically at any time. A burn node changes the velocity instantaneously for planning; execution uses a finite burn in the flight room and then the resulting osculating orbit is used.

**SOI transitions.** Each trajectory plan searches for the time when the vessel crosses the boundary of its current SOI:

- on exit, convert the child-relative state to a parent-relative state by adding the child's parent-relative velocity (patched conics);
- on entry, convert the parent-relative state to a state relative to the child body and compute the new conic.

Encounter detection is not limited to leaving the current SOI. While a craft is in a parent body's SOI, the solver also scans for future entries into the SOIs of that parent's children (for example, the Moon while the craft is in Earth's SOI). Once it is heliocentric, it scans for entries into any planet's SOI. The earliest valid encounter is scheduled as an event, and the patched-conic chain continues from the new reference frame. This is also how an accidental lunar or planetary flyby appears and can be used for a gravity assist.

The crossing is found by sampling for a sign change in distance-to-body minus SOI radius, then root-finding to the required precision. Sampling is adaptive to the craft's angular motion and the target SOI size; a fixed coarse interval is not sufficient for small or fast encounters. The planner checks for the earliest crossing before the next planned event. Because third-body perturbations are neglected inside an SOI, this is consistent and deterministic. Multiple crossings (e.g., leaving Earth, entering the Moon's SOI) are handled in chronological order.

**Gravity assists.** A vessel entering a moon's SOI is naturally deflected by that moon even without a burn. The planner can detect and display such a flyby. There is no dedicated gravity-assist optimizer in 1.0; a player can use a flyby that the Lambert solution or a manually edited trajectory happens to produce.

**Surface states.** A vessel on a surface has a body and site, not an orbit. Launch and landing transitions are represented by the surface/ascent/descent abstractions in Chapter 6. The orbital state above a site is generated by the site's latitude, longitude, target orbit, and launch azimuth/plane constraints. The server validates that the vehicle can deliver the required delta-v and TWR and that the chosen orbit is reachable from the site.

**Small-body exception.** Bodies whose nominal SOI radius is at, inside, or only a small multiple of their physical radius—Phobos and Deimos in this universe—are not given independent patched-conic SOI spheres. They are represented as microgravity surface sites inside Mars's SOI. A vessel approaching one stays on a Mars-centered trajectory; landing, ascent, and proximity operations around the body use a local site frame with a Mars-centered parent orbit. The SOI scanner excludes these bodies. This prevents impossible or unworkably thin SOI shells around such small bodies.

**Assumptions and limits.** No n-body, J2, drag, solar radiation pressure, or atmospheric forces. Minimum safe orbit altitude is enforced to avoid bodies' terrain. The Moon's actual inclination and the planets' inclinations are represented; plane changes have real delta-v costs.

### 15.3 Trajectory and mission planning

The planner has two levels:

1. **Route-level transfer solver.** Find candidate interbody trajectories over a time window.
2. **Vehicle-level feasibility.** Check that the vessel can execute each leg with its delta-v, TWR, thermal/boiloff, life-support, and power constraints.

For a transfer between two bodies around a common parent (for example, Earth to Mars around the Sun, or Earth orbit to the Moon around Earth), the solver samples departure and arrival times and solves Lambert's problem:

\[
\mathbf{r}_1 = \mathbf{r}_{dep}(t_0), \quad
\mathbf{r}_2 = \mathbf{r}_{arr}(t_1), \quad
\Delta t = t_1 - t_0.
\]

Lambert's problem returns the parent-centered transfer velocities. From those:

- **Departure:** compute the hyperbolic excess velocity relative to the departure body, then the burn required from the chosen parking orbit to enter the departure hyperbola.
- **Arrival:** compute the hyperbolic excess velocity relative to the arrival body, then the burn required to capture into the chosen arrival orbit, or the entry conditions for an atmosphere kit.

The search produces a porkchop grid of departure delta-v, arrival delta-v, and time of flight. The server/client can refine the selected grid point with a local optimizer. The final plan is verified by propagating the patched-conic trajectory and matching the predicted SOI events, not just by trusting the Lambert approximation.

The planner must handle:

- multi-revolution Lambert solutions when they are cheaper or necessary;
- inclination and plane changes (using 3D vectors, not the coplanar approximation);
- arrival into a target orbit with specified inclination and altitude;
- hyperbolic arrival and aerocapture (represented by an EDL kit mass and a reduced arrival burn);
- departure from a moving target (rendezvous with a station or another vessel);
- abort plans and return legs.

**Low-thrust trajectories (should-have / later).** Electric propulsion cannot be approximated as an impulse for long burns. A separate planner treats an electric burn as a **thrust arc** and represents the resulting trajectory as a sample table (position and velocity at fixed times, interpolated with cubic Hermite or equivalent). The planner uses a low-thrust approximation to seed a numerical optimizer; the server stores the resulting trajectory samples and autopilot execution. During a thrust arc, the player can warp if the arc is under autopilot. The low-thrust solver is a substantial feature and should not block the initial vertical slice. Chemical and nuclear-thermal high-thrust vehicles use maneuver nodes.

### 15.4 Maneuver nodes and finite burns

A maneuver node is a scheduled event with a target delta-v vector. In planning mode it is instantaneous. At execution:

- the server checks the vehicle's center of mass, engine availability, throttle limits, and propellant.
- for a high-thrust vehicle, it opens a flight room, or runs an autopilot tick at 60 Hz for the duration of the burn.
- the burn may be auto-centered around the planned time or started at a player-selected time.
- the flight room integrates thrust, mass loss, and orientation. The resulting orbit is recomputed from the state at engine cutoff.
- burn accuracy is recorded and reported. A manual burn may under- or overshoot.

For a cargo mission with an Auto policy, the server can simulate the finite burn deterministically without a client, then report the result. For a crewed or manually flown mission, time warp stops at the attention horizon and a flight room opens.

Low-thrust arcs are handled as precomputed spans and can be evaluated by the event-driven scheduler; a manual interruption converts the remaining arc into a new plan.

### 15.5 Event scheduler and warp execution

The Program has an event queue containing every known future state change. Events correspond to:

- trajectory events: maneuver start/end, engine ignition, staging, SOI boundary entry/exit, arrival, capture, coast hazard checks, collision risk, surface transition, docking capture deadlines;
- mission events: launch window, payload deploy, contract deadline, crew check;
- resource events: tank empty, life support reserve threshold, power deficit, production batch complete;
- financial events: payment due, payroll, grant milestone expiration, loan payment, margin call;
- market events: standing order fill, price band exit, auction close;
- social/system events: member join/leave, pending approval deadlines, scheduler heartbeat.

Events whose policy is Review or Hold have a **decision gate** at `event.time - lead_time` (or at the current time if that horizon has already passed). A gate is a first-class entry in the queue, and the underlying event is not eligible to execute until the gate is resolved. Events with an Auto policy have no gate. Failure checks use the same mechanism: they are scheduled world events at explicit checkpoints, not random per-tick draws. If a failure requires a human response, its check produces a gate and the clock stops.

To advance time, the Program uses this algorithm:

```text
advanceTo(requested_time):
    while now < requested_time:
        b = next_boundary(requested_time)   // min of target, next gate, next world event, next coarse tick
        apply_coarse_simulation(b.time)
        now = b.time
        if b is a decision gate:
            stop_with_attention(b.pending_event)
            return
        if b is a world event:
            apply_event(b)                  // may schedule new events and gates
        // if b is the target or an ordinary coarse tick, continue
    broadcast_state()
```

The scheduler never chooses a boundary beyond the earliest gate, so a lead-time horizon cannot be jumped over. When a gate is reached, the clock stops before the underlying event. If an accountable member, or a delegate with the relevant role, is online and not away when the gate opens, the gate waits for their decision; the resolution may confirm the planned action, change it, or trigger a contingency. If nobody with authority is available at that moment, the pre-declared contingency is applied as the resolution, provided one exists. A Hold policy without a pre-declared contingency leaves the Program stopped until an authorized member acts. Decision gates do not expire on wall-clock time; any deadline that can change Program state is itself a scheduled game-time event.

`apply_coarse_simulation` advances production, life support, markets, finance, research, and other rate-based systems from the current time to the target time. It must split intervals at resource thresholds and event times so that nothing is skipped; if it discovers a threshold or failure, it inserts that event or gate before advancing past it. A simple implementation uses daily or hourly timesteps plus exact boundary clipping; the important invariant is that the final state is independent of the requested warp chunk size.

The attention horizon is the time of the earliest decision gate. The scheduler does not need to simulate every object at high time resolution to find it; each plan can compute its own next gate.

Examples:

- A cargo craft in a transfer orbit has a Review-policy arrival burn 40 days away. Its gate is at 40 days minus 10 minutes; the Program jumps to the gate and stops.
- A factory produces 1.2 kg/s of propellant. Over a 200-day jump, production is integrated day by day; if a tank fills at day 83, the tank-full event splits the interval at the correct time and the factory throttles or stops.
- A crewed Mars mission's next maneuver is 3 months away. There is no reason to simulate day by day for trajectory; life support and food consumption are advanced by daily coarsening only because their stocks may hit thresholds. The scheduler can evaluate those analytically and schedule the threshold events in advance.

The client may request a rate, a target, or a "warp to next event." The server remains in charge of the actual jump size and can interrupt at any attention horizon.

### 15.6 Local flight rooms

Manual flight near a station, during a burn, or during a landing uses a separate high-frequency simulation context. Its mechanics:

- fixed 60 Hz integration;
- states for position, velocity, orientation, angular velocity, throttle, selected engines, RCS valves, and resources;
- thrust and torque from selected engines and thrusters;
- mass and center of mass changing with propellant consumption and transfers;
- target-relative frame for docking, including gravity gradient;
- port capture checks at each tick;
- collision checks against simple bounding volumes;
- 20 Hz snapshots to clients; input frames at 30 Hz;
- server-authoritative capture, collision, and resource outcomes.

The flight room is opened for a specific vehicle or stack and a specific operation. Its state is checkpointed into the Program's durable state at safe points (operation start, capture/abort, periodic checkpoint, member join/leave). If the server crashes mid-docking, the Program recovers to the last checkpoint and the member may have to repeat a short approach; the server never applies a corrupt docking result.

For a docked stack, the local simulation uses a single rigid body with a port graph for resource transfers and systems. Rotation and translation are integrated for the stack; attached vessels do not independently drift. The structural load limit at each port sets an acceleration cap.

**Prediction.** The client may run the same local-flight model on its own vehicle using its last snapshot and pending inputs. Snapshots from the server carry a sequence number. When a correction arrives, the client snaps or reconciles its local state. The server's state wins. This makes control responsive at 100–200 ms RTT without trusting the client.

**Docking authority.** Capture is a server decision. The client sends a `RequestCapture` intent. The server checks geometry, relative velocities, port compatibility, and docking permits. Permits are authorized by the target's custodian or by role permissions. On success, the server emits a capture event and merges the flight rooms.

### 15.7 Strategic resource and market simulation

The strategic layer is a rate-based simulation with event boundaries:

- **Production facilities** consume inputs and power at a rate, produce outputs at a rate, and generate heat. Throughput is limited by power, crew, storage, and maintenance. Each run produces batch completion events if the player wants them, but the aggregation may be continuous during long jumps.
- **Life support** consumes oxygen, water, food, and power per person per day. Recyclers recover a fraction. Reserves are tracked per settlement. Emergency depletion triggers an attention event.
- **ISRU** uses recipes and stored inputs; equipment can be switched on/off by the player or by automation. Power shortages reduce production of non-critical systems first.
- **Markets** use the stock/price model in Chapter 9. A market tick updates local stock from NPC baseline supply and demand and recomputes bid/ask. Orders fill at the tick's price or with a small price impact if the volume is large. External customer demand is generated as offers, not as an infinite bid.
- **Finance** applies monthly revenue, expenses, interest, and debt service. It emits warnings before any reserve or covenant breach.
- **Research** accrues points from staffed labs; projects complete on a date or when enough RP is spent.

These systems must be deterministic given their inputs and must not depend on wall-clock time. A market tick should use a fixed game-time interval (for example, one hour) or an analytically computed closed form. For very high warp, the server can batch ticks as long as the batch is exactly equivalent to sequential ticks (same rounding and event ordering).

### 15.8 Randomness and determinism

The server is the only source of gameplay randomness:

- launch failures, component failures, crew events, tourist demand, and investor/contract generation use a cryptographically seeded server RNG per Program;
- every roll that affects state is recorded in the event log along with its outcome, so debugging and replays can reproduce it;
- clients never receive future random outcomes;
- simulation mode uses a deterministic pseudo-RNG with failure events disabled, so players can test physics and costs without discovering the campaign's hidden rolls.

The simulation does not need cross-architecture deterministic floating-point behavior because only the server is authoritative. The client's predictions are visual and may be corrected. However, server runs must be deterministic given the same initial snapshot, command sequence, RNG seed, and content version; this is required for replay-based debugging and for testing that thread scheduling does not change results. Double-precision math on one server binary is assumed stable; transcendental functions should use a fixed math implementation if server patches or CPU architectures must interoperate on replays. For 1.0, server pinning and architecture-specific test images are sufficient.

Visual randomness (livery seeds, surface detail, star placement) is derived from stable entity IDs so that all clients see the same universe.

### 15.9 Data model and serialization

Core concepts:

- **UniverseDefinition:** bodies, sites, engines, technologies, modules, recipes, contract/grant templates, content version.
- **ProgramState:** current time, funds, ledger, cap table, assets, stations, sites, missions, contracts, grants, research, crew, market inventories/standing orders, members/permissions (IDs only), notification state.
- **VehicleBlueprint:** spec, solver version, generated result summary, geometry seed, revision history.
- **Asset:** an individual vehicle, stack, station, module, cargo lot, or settlement component with an ID, blueprint reference, location, state, and condition.
- **Mission:** objective, manifests, vehicles, route segments, command policies, reserve requirements, status.
- **TrajectoryPlan:** segments with orbital states, burns, surface operations, events.
- **FlightState:** transient high-frequency state for a flight room.
- **LedgerEntry:** immutable double-entry record with debit/credit accounts, amount, currency, reference, and time.

FlatBuffers are used for network messages, event payloads, and state snapshots; JSON is used for content definitions and for human-editable blueprint specs. IDs are stable 128-bit values (UUIDv7-like, generated by the server or a deterministic seeded generator for content). Money is an integer minor unit; resources are stored as integer grams or milligrams where conservation matters, and as doubles only for visualization and continuous rates. Game time is int64 microseconds.

Snapshots carry a schema version, content version, Program sequence number, and RNG state. A server rejects or migrates snapshots from an incompatible version; it never silently loads a newer schema. Blueprints additionally carry the vehicle solver version, and existing hardware keeps the results of the solver version that created it.

The detailed schema sketch and message catalog are in Appendix C.

---

## 16. Procedural vehicle implementation

### 16.1 Core types and boundaries

The shared core exposes a small, testable interface:

```cpp
struct VehicleSpec {
    Archetype archetype;
    MissionProfile profile;      // ordered legs and constraints
    PayloadSpec payload;         // mass, volume, crew, power, ports, kits
    EngineFamilyId engineFamily; // or Auto
    PropellantId propellant;     // optional / auto
    int stageCount;              // 1..N
    ReusePolicy reuse;
    HumanRating humanRated;
    DesignConstraints limits;     // diameter, height, TWR, cost, acceleration
    DesignPriority priority;
    double reserveFraction;
    uint64_t seed;               // presentation only; physics is deterministic
};

struct VehicleBlueprint {
    Hash256 specHash;
    SolverVersion solverVersion;
    TechEpoch techEpoch;
    MassBudget mass;
    std::vector<StageResult> stages;
    PerformanceSummary performance; // delta-v, TWR, burns, payload
    CostBreakdown cost;
    ReliabilityEstimate reliability;
    GeometryRecipe geometry;
};

Result<VehicleBlueprint, DesignReport>
generateVehicle(const VehicleSpec&, const TechState&, const UniverseDef&);
```

The client and server call the same `generateVehicle`. The client may preview a design with the local copy; the server regenerates it during ordering and rejects any mismatch between the submitted blueprint hash and the authoritative result. The returned `DesignReport` on failure contains the violated constraints and deterministic suggestions rather than an opaque error.

### 16.2 Solver pipeline

1. **Normalize the profile.** Expand each mission leg into a delta-v and environment requirement. Add the requested reserve. Apply any special constraints (for example, "this leg must use a vacuum engine," "landing TWR between 1.05 and 2.0," "diameter limited to 5.2 m").
2. **Resolve stage roles.** Given the archetype and stage count, assign stages top-down (upper/ascent/lander/descent/first). If the stage count is Auto, search a small range (typically 1–5) and choose the best result under the priority.
3. **Enumerate discrete candidates.** Engine family assignments per stage, reusable options, parallel boosters, and the number of engines per stage. The search is bounded: no more than a few thousand candidates for typical inputs, pruned by compatibility and role.
4. **Solve per-stage masses.** For a candidate engine/engine-count assignment and a proposed delta-v split, solve the closed-form mass equation top-down with fixed-point iteration for engine count and geometry-dependent structural mass.
5. **Check constraints.** Reject candidates that violate TWR, acceleration, landing throttle, geometry, fairing, height, diameter, stage structural limits, or the positive-denominator condition.
6. **Optimize the split.** Use deterministic local search over the delta-v split, starting from equal splits and several weighted splits. Because the engine-count decisions are discrete, evaluate neighboring candidates and keep the best finite number of results.
7. **Score.** Apply the player's priority weights: cost, gross mass, reliability, and build time. Return the best feasible candidate and the top alternatives. If none is feasible, return the closest candidates and the binding constraints.

### 16.3 Stage mass fixed point

For stage \(i\), let \(P_i\) be the mass above the stage, \(k_i\) the structural coefficient, and \(e_i\) the engine mass. The closed-form propellant mass is:

\[
m_{p,i} = \frac{(R_i - 1)(P_i + e_i)}{1 + k_i - R_i k_i},
\quad R_i = \exp\left(\frac{\Delta v_i}{g_0 I_{sp,i}}\right).
\]

The engine mass depends on the chosen engine count, which depends on the thrust requirement, which depends on the initial mass. The fixed point is:

```text
repeat:
    solve m_prop for the current engine count and engine mass
    M0 = P + (1 + k) * m_prop + e
    required_thrust = min_TWR * local_g * M0
    new_count = ceil(required_thrust / thrust_per_engine)
    if new_count == count: break
    count = new_count
    e = count * engine_mass + mount_mass(count)
until converged or iteration limit
```

The iteration can cycle because engine count is discrete. The solver should evaluate both neighboring counts and choose the feasible one with lower objective cost, or report infeasibility if neither satisfies all constraints. An engine family has a maximum practical count; beyond that, the generator should suggest parallel boosters or a different family rather than an implausible cluster.

For multi-stage vehicles, the stages are solved from the top down. The top stage's payload is the actual payload; each lower stage's payload is the total mass of everything above it. The delta-v split is the main continuous coupling between stages.

### 16.4 Discrete optimization and search

The optimization problem is mixed-integer and non-convex because of engine counts and discrete engines. A full branch-and-bound implementation is unnecessary for small instances. A reliable approach:

- enumerate stage engine-family assignments within a small role-appropriate set;
- use a deterministic multi-start over delta-v splits (equal, cost-weighted, mass-weighted);
- run pairwise-transfer coordinate descent on the simplex of splits;
- re-evaluate hard constraints at each candidate;
- keep the best few solutions so the UI can show trade-offs ("lower cost but 12% less reliable").

The solver must be deterministic and bounded in **work**, not wall-clock time. Define a fixed budget—for example, a maximum number of candidate designs evaluated and coordinate-descent iterations—that is part of the solver version. The same spec, technology epoch, and solver version must produce the same result on the client and the server. If the budget is exhausted, return a deterministic "best found within budget" result with a warning; never let a timeout decide between candidates. The client may display provisional progress while the solver runs, but the submitable result is the one produced by the same standard budget the server will use. A UI watchdog may abort a job for responsiveness, but it reports an interrupted job, not a different design.

Parallel boosters are enumerated as a discrete option: number of boosters, solid or liquid, and whether they are recovered. For each candidate, the booster delta-v is solved along with the core stages. Reusable first stages add a recovery leg (with its own delta-v, landing kit, and recovery cost) and a reflight model.

### 16.5 Cost and reliability model

**Cost** is a sum of line items with technology and scale modifiers:

- tank and structure mass × material cost per kilogram;
- engine count × engine unit cost (scaled by thrust class and family);
- avionics, power, thermal, and payload integration;
- fairing, interstage, adapters, recovery hardware, human-rating equipment;
- integration and test labor, launch-site operations;
- expected refurbishment and recovery cost for reusable stages.

Manufacturing learning reduces the recurring cost of a design family over its production run. The learning curve depends on cumulative units built of that family, not on the number of designs. It should be visible in the cost sheet so players can see why the tenth unit is cheaper than the first.

**Reliability** is a first-order system model:

- each component class has a base failure probability per relevant interval;
- engine count, stage count, novel technology, and human-rating complexity increase risk;
- successful flights reduce uncertainty and modestly improve the estimate;
- redundant systems and abort equipment reduce the consequence or probability of mission loss;
- the result is reported as an estimate with a confidence interval, not a guarantee.

The server makes the actual rolls. The client uses the same model only for planning and simulation. Human rating requires both an estimated reliability threshold and a successful test campaign; a new engine cannot be crew-rated solely by paying more.

### 16.6 Blueprint identity, caching, and versioning

A canonical form of the spec plus the technology epoch and solver version hashes to the blueprint identity. Canonicalization rules:

- fields are encoded in a fixed order and units;
- floats are rounded to a documented precision before hashing;
- optional fields are either absent or explicitly null in one defined way;
- the presentation seed is excluded from the physical hash.

Generated results are cached in memory by hash on the server; the client caches results and mesh data in an LRU. A blueprint stores enough provenance to reproduce and display it:

- spec and solver version;
- tech epoch;
- mass and cost summary;
- geometry recipe seed;
- blueprint hash;
- creation time and creator;
- revision history.

When the solver changes, new designs use the new solver. Existing hardware keeps its generated performance. A migration tool can offer a "regenerate with current solver" operation that creates a new revision and requires explicit approval; it never silently changes a flying vehicle.

### 16.7 Procedural geometry

Geometry is a pure function of the blueprint's dimensions, engine choices, kits, and a presentation seed. The pipeline:

1. Build a stage tree (stages top to bottom, boosters attached, payload on top).
2. Generate primitive parts using shared parametric builders: pressure vessels, interstages, adapter cones, engine bells, tanks, trusses, solar panels, radiators, docking rings, capsules, legs, fins, and fairing shells.
3. Arrange parts by layout rules and validate against clearances, port positions, and stage separation.
4. Merge into per-material vertex/index buffers; attach material IDs and simple PBR parameters.
5. Generate LODs and optional collision/port proxies.
6. Produce a deterministic geometry hash for caching and server/client consistency.

Meshes are generated from worker threads in the client and uploaded on the main thread. Repeated parts (engines, solar panels, identical station modules) are instanced. Stage separation and solar-array deployment are transforms of named nodes, not skinned meshes. Surface bases use the same primitive kit plus terrain-pad geometry.

The generator does not need to produce engineering-grade internal layouts. It must produce recognizable, plausible silhouettes and correct port placements. Readability beats mechanical completeness: a player should be able to tell a two-stage methalox rocket from a hydrolox stack, and should be able to find the docking port.

### 16.8 Tests and invariants

At minimum:

- hand-computed examples for the rocket equation and closed-form mass solution;
- all returned designs satisfy their hard constraints and have non-negative mass/cost;
- stage delta-v sums to at least the required value plus reserve;
- deterministic output for the same spec, tech epoch, and solver version;
- no feasible design is rejected because of an engine-count iteration cycle;
- the geometry generator always returns a valid mesh with finite vertices for any accepted spec;
- server regeneration matches the client's submitted blueprint hash.

Property-based tests should generate thousands of random valid specs and assert these invariants. Known designs (for example, a simple lunar lander and a heavy Earth launch vehicle) serve as golden tests to catch unintentional balance or performance changes.

---

## 17. Multiplayer and networking

### 17.1 Session lifecycle

1. **Authentication.** The browser completes an OAuth/OIDC-style sign-in over HTTPS and receives a short-lived session ticket. The game UI never sees passwords.
2. **Program selection.** The account service lists Programs the member belongs to and Programs they can join by invitation. The player may create a new Program.
3. **Routing.** The gateway resolves the Program's current owner node, or asks the cluster to load it there. A load request takes a global Program lease so that two nodes cannot serve the same Program.
4. **WebSocket session.** The client connects to the gateway with the Program ID and session ticket. After authentication, the gateway proxies the connection to the Program node. The WebSocket subprotocol and protocol version are negotiated in the handshake.
5. **Snapshot.** The Program actor creates a consistent snapshot, including the current Program sequence number, time-warp state, asset list, and a view of active flight rooms. The client receives a full snapshot, then incremental events.
6. **Live session.** Commands and events flow until the member disconnects or is removed. On disconnect, the actor removes their time intent, control seats, and presence after a short grace period.
7. **Unload.** When the last member disconnects, the actor writes a final snapshot, releases its lease, and can be evicted. A Program with no connected member consumes no simulation CPU.

### 17.2 Transport and connection model

**Baseline: binary WebSocket over TLS.** It is supported in every target browser and works with standard reverse proxies. It is reliable and ordered. WebSocket's head-of-line blocking is acceptable for this game because flight inputs are tiny and the snapshot rate is moderate; the client predicts local control. If profiling later shows that TCP queueing harms manual docking under real-world conditions, WebTransport's unreliable datagrams can be added for flight input and snapshot messages without changing the game protocol semantics.

**Upgrade: WebTransport.** Where available, the game can negotiate a WebTransport connection for datagram channels (latest-state flight updates) while keeping control messages on a reliable channel. It must be treated as optional; self-hosted servers and browsers without support fall back to WebSocket. Nothing in the simulation may depend on unreliable delivery.

**Voice.** Voice chat is not a game-state transport. It can be an optional WebRTC service or third-party integration. It must be muted by default, clearly indicated, and independently controllable per member. Text chat is part of the game protocol and is persisted or ephemeral according to Program policy.

**No peer-to-peer authority.** A member's browser is never the authority for Program state. This avoids host migration, NAT traversal for gameplay, and a large class of cheats. A community server may be self-hosted, but it is still a dedicated server process.

### 17.3 Protocol shape

Every message is a length-prefixed FlatBuffer envelope:

```text
Envelope {
    protocol_version: uint16
    message_type: uint16
    program_epoch: uint64           // increments whenever a node acquires the Program lease
    program_sequence: uint64        // for state-changing events/broadcasts
    session_epoch: uint32           // server-issued at each connection
    command_id: uuid128             // client-generated stable key for strategic commands
    command_sequence: uint64        // monotonic within the session; also the input sequence for flight frames
    program_time_us: int64          // logical time when relevant
    payload: [ubyte]                // typed FlatBuffer body
}
```

Message families:

| Family | Direction | Examples |
| --- | --- | --- |
| **Session** | both | Hello, JoinProgram, Snapshot, Resync, Ping/Pong, VersionReject |
| **System state** | server → client | ProgramSnapshot, ProgramDelta, TimeState, Presence, MemberJoin/Leave, Notifications |
| **Commands** | client → server | OrderVehicle, CommitMission, AcceptContract, SetTimeIntent, StartTransfer, RequestCapture, SpendApproval, ChangeRole |
| **Command results** | server → client | CommandAccepted/Rejected with reason and affected entity IDs |
| **Flight** | both | FlightInput, FlightSnapshot, FlightRoomOpen/Close, SeatChange, DockingPermit |
| **Social** | both | ChatMessage, PingMarker, MissionLogEntry |
| **Auth/ops** | both | SessionTicket, RateLimitWarning, ServerShutdown |

Strategic state-changing commands use a stable 128-bit idempotency key. Retrying the same key returns the original result instead of applying it twice; the key and its result are retained for the life of the Program. The server issues a new `session_epoch` at each connection, and every command must carry a strictly increasing `command_sequence` within that session. Commands from an older epoch are rejected unless they are recognized idempotent retries. Flight inputs use the same sequence field but are never replayed across sessions; a reconnect starts a new session and a new flight-room snapshot. `program_epoch` changes whenever a node acquires the Program lease. Clients track the highest epoch they have seen; a newer epoch triggers a resync, and broadcasts from an older epoch are ignored. Events carry a monotonically increasing Program sequence number. Clients apply events in order; if a gap is detected, they request a fresh snapshot instead of guessing.

The protocol has explicit limits: maximum message size, maximum commands per second per member, maximum chat length, maximum number of active clients per Program, and maximum number of Programs per account. Oversized or malformed messages are rejected before they are parsed into game commands.

### 17.4 Tick rates, snapshots, and prediction

| Channel | Rate | Notes |
| --- | ---: | --- |
| Strategic state | event-driven | Events occur when something happens, not on a fixed clock. |
| Program clock broadcast | 1–2 Hz while running, plus each state change | Includes effective rate and blockers. |
| Flight input | 30 Hz | Small fixed-size frames with sequence numbers. |
| Flight snapshot | 20 Hz | Fixed-size kinematic/resource state for craft in active flight rooms. |
| Flight tick | 60 Hz | Authoritative integration on the server. |
| Presence | on change, plus heartbeat | Heartbeat detects silent disconnects. |

**Client prediction.** For the vehicle in the member's control seat, the client advances the same local-flight equations from the latest snapshot with pending inputs. It displays the predicted state immediately. The server snapshot includes the last processed input sequence; the client discards acknowledged inputs and reconciles its state against the authoritative snapshot. If the correction is small, it can blend it over a few frames; if large (collision, capture, authority change), it snaps.

**Interpolation.** Other vehicles are rendered slightly in the past, between two latest snapshots, using an interpolation delay of roughly 100–150 ms. That hides jitter without making remote craft look teleporting. The delay is configurable by the client and adjusted with network conditions.

**Server input handling.** The server stores the most recent input state per pilot. It does not replay a backlog of delayed stick movements; stale input frames are ignored in favor of the latest valid one. This keeps control responsive on a laggy link. Where the server needs a short input history for reconciliation, it keeps a bounded ring buffer per flight room.

**Clock sync.** Ping/pong estimates RTT and an offset between client monotonic time and server tick time. Program time is sent explicitly; the client never infers it from wall-clock time. When warping, clients display predicted positions but do not need a continuous 60 Hz stream.

### 17.5 Time-warp state machine

The server maintains:

```text
TimeState {
    program_time_us
    effective_rate        // 0, 1, 10, ..., 100000
    rate_limit_reason     // pause, flight room, member intent, event
    member_intents[]      // member id -> pause/rate/warp_next/away
    blockers[]            // human-readable reasons
    attention_event       // optional
    active_flight_rooms[]
}
```

Transitions:

- An intent change recomputes the minimum rate among connected, non-away members. Away members are excluded. A new member defaults to 1× until they choose otherwise.
- If every connected member is away, the effective rate is zero; the Program pauses until someone returns or sets an intent. "Away" prevents a member from blocking time, not from participating later.
- If any flight room is active, the effective rate is capped at 1× and cannot be raised above 1× until it closes or is released.
- A pause by any connected member lowers the rate to zero. The UI states who paused and offers "ask to resume" (a chat/ping), not a silent override.
- A `warp_next` request is a vote for a direct jump. It triggers immediately when every connected, non-away member requests it. If only some request it, it counts as the highest warp setting for the minimum-rate calculation, so it never blocks someone else's lower rate; the UI shows that the direct jump is waiting on the others.
- The server computes the earliest decision gate and refuses to advance past it. When the gate is reached, it opens the attention event, sets the rate to zero, and broadcasts.
- The local user can resolve gates they are authorized to handle; resolution may be a yes/no, choosing an abort option, or confirming a planned burn. Each plan declares a contingency and, where relevant, a scheduled game-time deadline. No wall-clock timeout changes state while the clock is paused.
- A failed server flight room, a member disconnect during an active manual operation, or a new join can force a pause. The UI explains which rule fired.

The server owns the authoritative state. The client can pre-display an expected state ("warp would stop at the lunar encounter in 6 days") but cannot commit it.

### 17.6 Flight rooms and docking

A flight room has:

- one or more vehicles (including a docked stack);
- a set of control seats, each bound to a member;
- an operation type (burn, docking approach, landing, manual coast);
- an authoritative tick counter and input queues;
- resource and condition state;
- exit conditions (operation complete, aborted, pilot released, vehicle destroyed).

Seat changes and permission changes are serialized by the actor. The server accepts inputs only from the current seat holder. The target's custodian or a Flight Director can grant a docking permit; permits are single-operation and expire. If a permit is denied, the approach can continue but capture is rejected.

Only the vehicles in flight rooms are streamed at 20 Hz. A large Program with a dozen coasting missions sends no per-tick flight data for them. When a manual interface opens, the actor creates a full flight-room snapshot for the client.

### 17.7 Security and fair play

The threat model assumes the client can be modified, its messages can be replayed, and account credentials can be stolen outside the game.

- **Server authority.** Client never sends asset state, mass, cost, rewards, or orbital elements that the server treats as truth. It sends commands and inputs; the server derives all outcomes. A blueprint submission is regenerated from its spec.
- **Permission checks.** Every command is authorized against the member's roles at execution time, not at UI render time. The UI hiding a button is convenience, not security.
- **Input limits.** Rate limits, queue caps, and backpressure prevent flooding. Commands are validated for type, range, target existence, timing, and financial/resource feasibility.
- **Replay protection.** Idempotency keys and session-bound sequence windows prevent duplicate grants. Event sequence numbers prevent stale clients from applying old results as current.
- **Economy integrity.** Ledger transactions are double-entry and reconciled periodically. Market trades are settled by the server; clients cannot set prices or create stock. One-time grants, payouts, and insurance claims are keyed.
- **Randomness.** Gameplay randomness is generated on the server with a cryptographically strong source and recorded. Clients cannot peek at future failures or rare events.
- **Authentication.** OIDC/OAuth; short-lived session tickets; WebSocket ticket bound to the authenticated account; TLS everywhere. Invite codes are single-use or time-limited and can be revoked.
- **User content.** Names, chat, and livery text are length-limited, sanitized, and subject to the service's Code of Conduct. Reports and blocking are available.
- **No client-side anti-cheat spyware.** Because the server is authoritative, the game does not need to scan the player's machine. It relies on validation and behavioral limits.
- **DoS resistance.** Enforce per-connection frame limits, decompression limits, and authentication before expensive Program loads. Rate-limit Program creation and invitation generation.

### 17.8 Protocol versioning

Protocol and content versions are part of the handshake. On version mismatch, the server rejects the session with a machine-readable reason and the minimum required client version. The client shows a reload prompt. Old clients are not allowed to connect to incompatible Programs. Blueprint and content versions are stored with saved records so that a newer server can still render or migrate them.

---

## 18. Threading and concurrency

### 18.1 Server concurrency model

The server has three main roles:

1. **I/O threads.** Accept connections, perform TLS/WebSocket I/O, parse frames into commands, and enqueue them to the owning Program actor. One or a few event-loop threads per core set can handle many sockets.
2. **Program actors.** Each Program is a single-threaded logical actor scheduled on one worker at a time. It processes mailbox messages, timers, and active flight-room ticks. It never shares mutable state with another actor.
3. **Job workers.** Short, read-only compute tasks (route validation, large planning requests, serialization, snapshot compression, simulation previews requested by clients) run on a pool, using immutable snapshots. Results are sent back to the actor as messages and revalidated before they mutate anything.

A simple implementation uses an actor loop per Program:

```text
while running:
    wait for next timer or mailbox message
    process batch (bounded by time/count)
    if flight rooms active: tick at fixed 60 Hz schedule
    if strategic events due: run warp/advance logic
    if dirty: write snapshot/checkpoint or journal events asynchronously
```

The scheduler guarantees at most one worker processes a Program at a time, even though it may move between workers. Program access uses a lease keyed by Program ID to prevent split-brain loading.

Programs are independent, so concurrency scales with the number of active Programs. Within a single Program, parallelism is in read-only jobs and in independent flight rooms; the actor serializes their commits. This is a deliberate choice: co-op Program state is small, and correctness is worth more than fine-grained parallelism inside one Program.

**Flight-room ticks.** At 60 Hz, the actor updates each active flight room. With eight members and a few active rooms, this is a small amount of work. If a Program has many simultaneous active flight rooms, the actor can cap manually controlled rooms per Program or offload the pure integration math of independent rooms to jobs and have the actor commit the results; the simple actor path is the default.

**Persistence without blocking.** Journal appends and snapshots are written by I/O/persistence threads. Strategic commands that must be durable before acknowledgment use a group-commit queue: the actor submits an event batch, the persistence worker writes it, and the client receives the acknowledgment when durable. Flight inputs are not individually durable; periodic checkpoints keep them recoverable. The actor's in-memory state is authoritative during a session, and the snapshot + journal can reconstruct it after a crash.

**Backpressure.** Each connection has a bounded outgoing queue. Slow clients are sent snapshots less frequently and, if they fall too far behind, are disconnected with a resync reason. A client that floods inputs is rate-limited and ignored. A Program that cannot keep up with its configured tick rate sheds optional work (lower snapshot rate) before it drops state updates.

**Failure isolation.** A crash in one Program actor must not corrupt another. Actors catch simulation errors at command boundaries, log the event, and mark the Program for recovery. Program state is immutable across worker threads except through the actor mailbox. Thread-local allocators and lock-free queues are optimizations, not requirements for correctness.

### 18.2 Client concurrency model

The browser client has:

- a **main thread** that owns the DOM, the WebGPU device, the Emscripten main module, input, and the visible client session;
- **WebAssembly pthread workers** created by Emscripten for CPU jobs;
- optionally, a **JavaScript transport worker** that owns the WebSocket and moves opaque frames to/from a SharedArrayBuffer ring;
- the browser's own GPU process, which executes WebGPU work asynchronously.

Main-thread work each frame:

- poll incoming network data from the ring;
- apply queued authoritative events and snapshots to the Program view;
- advance the local prediction and interpolation;
- dispatch finished worker jobs (meshes, searches) into renderer state;
- issue WebGPU commands and let the browser present;
- post small UI view-model updates to TypeScript.

Worker jobs include:

- procedural mesh generation and LODs for new blueprints;
- transfer-window and porkchop searches for the Mission Planner;
- low-thrust or high-fidelity simulation previews;
- procedural terrain patches around sites;
- geometry compression/upload preparation;
- serialization/deserialization of large snapshots;
- route and logistics optimization for automation.

The main thread must remain under budget. Long-running work is split into chunks if it might exceed a few milliseconds. Jobs that are obsolete (for example, a porkchop search for a mission the player already closed) can be canceled through an atomic cancel flag.

### 18.3 WebAssembly threads and SharedArrayBuffer

The threaded build needs:

- Emscripten pthreads and shared WebAssembly memory;
- `SharedArrayBuffer` support (cross-origin isolation);
- `Atomics`-based job queues and wakeups;
- JS/WASM typed arrays that are re-created if memory grows.

Representative (not final) build flags:

```bash
emcmake cmake -S . -B build-wasm -DCMAKE_BUILD_TYPE=Release

em++ ... \
  -std=c++20 -O3 -flto -pthread -msimd128 \
  --use-port=emdawnwebgpu \
  -sMODULARIZE=1 -sEXPORT_NAME=createLongAscentModule \
  -sSHARED_MEMORY=1 -sPTHREAD_POOL_SIZE=6 \
  -sALLOW_MEMORY_GROWTH=1 \
  -sENVIRONMENT=web,worker \
  -sEXPORTED_FUNCTIONS=... \
  -sEXPORTED_RUNTIME_METHODS=...
```

The exact pthread flags and memory-growth limits must follow the Emscripten version in use and be verified in all target browsers. The worker count should be derived at runtime from `navigator.hardwareConcurrency` and clamped (for example, to 2–6 workers) to avoid oversubscribing low-end machines. Memory growth with threads requires careful atomic coordination; the job system must not hold raw pointers across a growth event without pinning or reacquiring views.

**Thread-safety rules for the client:**

- Only the main thread calls WebGPU, DOM, or Emscripten JS imports that touch browser APIs.
- Worker threads operate on job-owned data and SharedArrayBuffer ring buffers. They never mutate renderable scene objects directly; they produce results consumed by the main thread.
- Each job has a clear owner and an explicit result handoff. No global mutable singletons are touched by workers.
- Cancellation and shutdown use atomics, not data races.
- A worker must not call into JavaScript synchronously unless explicitly designed and proxied by Emscripten; the default is pure C++ computation.

**Threaded build fallback.** If cross-origin isolation is unavailable (for example, an embedded deployment that cannot set headers), the site should show an explanation and offer a single-threaded build. The game logic remains correct; heavy generation and searches run on the main thread in small chunks, which is slower. There is no SharedArrayBuffer in this mode, so the optional transport worker is omitted and live telemetry/input use copied C ABI buffers instead of SAB rings. There is no silent broken state.

### 18.4 Data ownership and frame budgeting

A useful discipline is that every piece of state has exactly one owner:

| Data | Owner | Access from other threads |
| --- | --- | --- |
| Authoritative Program state | Program actor | Immutable snapshot passed to jobs |
| Flight-room state | Program actor | Copy in snapshot to clients; no direct sharing |
| Client Program view | main-thread client | Read-only on workers via copies |
| Renderer scene objects | main thread | Worker produces mesh data only |
| Network send/receive buffers | transport/ring owner | Atomics-protected ring slots |
| Job results | worker then main | Ownership transferred; sender no longer touches |

The main thread's frame budget target is 16.67 ms at 60 fps: aim for under 5 ms of client logic/state application, under 6 ms of command encoding, and keep the remainder for browser and presentation overhead. WebGPU rendering itself runs on the GPU, but command encoding still costs CPU time. Use GPU timestamp queries, when available, for analysis and maintain a frame-time percentile dashboard in development builds.

### 18.5 What not to parallelize

- Do not create a thread per vehicle, per orbit, or per program. The units of work are too small and the overhead would dominate.
- Do not parallelize authoritative commands within one Program. The actor is the serialization point for correctness.
- Do not have workers mutate shared scene or UI state under a mutex; hand off owned results.
- Do not use worker threads to hide a main-thread design problem; if the main thread does expensive work every frame, fix the work split.
- Do not assume the GPU is the bottleneck. Browser and WebGPU command encoding CPU cost often dominate in procedural scenes.

---

## 19. WebGPU rendering

### 19.1 Reusing the prototype, not the prototype's scope

The renderer should start from the proven Aether Drift pipeline and be reorganized around game needs:

- WebGPU instance, adapter, device, canvas configuration, and device-lost handling;
- HDR render targets, MSAA scene pass, depth, bloom chain, and composite tone mapping;
- procedural sky and planet shaders, noise toolbox, ring/particle patterns;
- camera matrices and per-frame uniform packing;
- embedded WGSL build pipeline.

New renderer capabilities:

- large-world, camera-relative positioning across orbital and local scales;
- instanced/merged procedural vehicles and stations with LODs;
- orbit ribbons, trajectories, and predicted paths;
- a global map mode with readable labels and selection;
- engine plumes, RCS jets, staging debris, and surface dust;
- docking guidance overlays and target markers;
- 2D and 3D transitions without loading a new scene;
- multiple simultaneous camera views (optional picture-in-picture for mission control, later).

### 19.2 Render pipeline

The frame is organized as a render graph:

1. **Update.** Camera matrices, object transforms, sun direction, time-of-day, screen-space data, and label anchors are computed in double precision on the CPU and converted to camera-relative floats.
2. **Visibility / culling (optional compute).** For scenes with many instances (stations, constellations, debris), compute shaders cull against frustum and distance and write compacted indirect draw arguments. For small scenes, CPU culling is enough.
3. **Far pass.** Sky, stars, sun, distant planets, and orbit-scale objects are rendered in a far-field projection with their own depth distribution. The depth buffer is then cleared for the local pass.
4. **Local scene pass.** Nearby planets (as background geometry), the active vehicle or station, nearby craft, effects, and local terrain are rendered with a reversed-Z projection into the HDR target.
5. **Transparents and overlays.** Engine plumes, RCS, docking alignment guides, orbit ribbons, target reticles, and selection outlines are blended.
6. **Bloom.** Prefilter, downsample, and additive upsample chain.
7. **Composite.** Exposure, bloom mix, ACES-style tone mapping, chromatic aberration, vignette, grain, optional sun flare, and sRGB encoding to the swapchain.

The existing prototype's split between far-field celestial rendering and local geometry is a useful starting point. The game adds a strict distinction between **flight space**, **orbital map**, and **system map**, each with its own camera, scale compression, and level of detail.

### 19.3 Scale and depth precision

The solar system spans more than \(10^{13}\) meters. GPUs have 32-bit floats, and shader code in core WebGPU does not have 64-bit floating point. The CPU simulation uses doubles; rendering must never convert absolute positions to float before subtracting the camera.

**Floating origin.** Every frame, the renderer subtracts the camera's double-precision position from each object's double-precision position, then casts the result to float. This keeps nearby geometry precise. The camera itself is at the origin. Object transforms and physics state stay in double precision on the CPU.

**Scale domains.**

- **Local flight view:** true metric scale around the active craft and within roughly \(10^5\)–\(10^6\) m. Reversed-Z with a near plane appropriate to cockpit/docking distances. Nearby planets are drawn as large spheres in a far layer.
- **Orbital map:** distances compressed or scaled for readability, with true-scale labels and a camera that automatically clips the far side of the orbit. Trajectories and SOIs are the primary visual objects.
- **System map:** compressed distances between bodies, real angles and relative positions from the ephemeris, and a separately scaled body icon. The map is explicitly diagrammatic; it is not a to-scale view of the inner solar system.

The transition between domains is a cross-fade or a kinematic camera move, not a teleport. A player should always understand which scale they are looking at. The HUD displays the current domain and the distance scale.

**Orbit lines** can span millions of kilometers and need to be readable at both map and flight scale. They are generated as screen-space-width ribbons rather than absolute-width primitives. The CPU samples the conic into a polyline; the vertex shader offsets vertices perpendicular to the screen-space direction to keep the line a consistent pixel width. Rendering as line strips is not reliable across WebGPU implementations because line width is not consistently supported. The line is clipped to the visible scale domain and fades with distance.

### 19.4 Bodies, terrain, and sky

- **Sky:** reuse the prototype's procedural star field, galactic band, and nebula. The sky is drawn at infinite distance, rotated by the camera, and dimmed near bright bodies. No skybox textures.
- **Planets and moons:** sphere mesh with analytic or procedurally generated albedo, normal, and roughness from noise; a gradient atmosphere shell; analytic sun lighting; eclipse/shadow computation in the fragment shader or via a small shadow lookup. At map scale, use lower tessellation and simplified shading. At surface scale, near-site terrain uses a deterministic heightfield mesh with multiple LOD rings.
- **Atmosphere:** limb scattering and a transparent shell for Earth, Mars, Titan, and Venus (post-launch) based on the existing shader approach. No volumetric weather simulation.
- **Surface sites:** a local patch of terrain is generated around each site when the camera is near it, using the site seed and body parameters. Landing pads, rocks, ruts, and base structures are procedural meshes. This is scenery, not a collision heightfield; landing outcome is still resolved by the flight model.
- **Rings and asteroid fields:** reuse the prototype's ring and instancing techniques where applicable. Belts can be emphasized visually with representative asteroids and a density field, but the simulation is site-based rather than every-rock.

No textures or mesh assets are downloaded. Procedural detail scales with the quality tier. Every procedural generator uses stable seeds derived from body/site IDs so that all clients see the same terrain and all sessions see the same landmark.

### 19.5 Vehicles, stations, and trajectories

**Vehicles.** Mesh data is generated from blueprint geometry on worker threads, cached by geometry hash, and uploaded once. Rendering:

- one draw per blueprint geometry/material group where possible;
- instancing of repeated parts and repeated station modules;
- LOD levels for small on-screen silhouettes;
- named nodes for stage jettison, engine gimbal, solar array rotation, radiator orientation, and docking port alignment;
- no skeletal animation; staging uses node transforms and newly separated objects;
- generated materials distinguish metal, composite, insulation, engine metal, solar cells, radiator surfaces, and propellant tanks; material records are compact uniform data, not per-object textures.

**Orbit and trajectory visualization.** The server/client send conic element sets and burn plans; the CPU samples them. The renderer draws:

- the active vessel's current orbit;
- the planned post-burn orbit;
- encounter/intercept markers;
- SOI boundaries and target orbit rings;
- apoapsis/periapsis/ascending/descending node markers;
- the predicted path of a transfer, including arrival and landing legs.

The map view can show all vehicles in a Program, but declutters labels and draws icons by mission type. A clicked object's details appear in the DOM inspector, not as WebGPU-rendered text.

**3D labels and markers.** DOM/SVG overlays are used for most text because they are accessible and crisp. WebGPU draws the 3D anchors, reticles, velocity vectors, and docking guides. A small signed-distance-field text atlas is a later option for dense in-world labels, but it is not needed for the first playable.

### 19.6 Compute and effects

WebGPU compute is used where data-parallel GPU work clearly wins:

- **Engine plume particles:** tens of thousands of short-lived particles simulated from emitter state; additive/emissive shading; depth-aware, with vacuum expansion and surface-dust interaction. RCS puffs are much smaller versions of the same system.
- **Staging debris and ice:** instanced particles with simple ballistic paths relative to the camera/scene; game state tracks only large debris.
- **Visibility culling and LOD selection:** compute compaction into indirect draws when object count justifies it.
- **Orbit ribbon tessellation / screen-space expansion** (vertex shader may suffice; compute optional).
- **Procedural terrain detail:** optional compute-generated height/displacement tiles for near-site terrain. The safest first implementation is CPU-generated LOD chunks with deterministic seeds.
- **Post-processing support passes** (bloom, histogram/pre-exposure if used later).

Compute should not be used to run authoritative game logic. Physics outcomes remain CPU-side and server-authoritative. GPU particle effects are cinematic and may be purely local; they never determine gameplay results.

### 19.7 Quality, device loss, and graceful degradation

The renderer supports quality tiers:

- **Low:** 0.75 render scale, no MSAA, reduced bloom levels, fewer particles, simpler planet LOD, no compute culling.
- **Medium:** 1× scale, 4× MSAA where headroom allows (otherwise no MSAA), standard bloom, moderate particles/LOD.
- **High:** native/1.25× scale, 4× MSAA, full bloom, more particles, higher planet LOD, optional TAA-like accumulation if it can be made stable.

WebGPU's standard sample counts are 1 and 4; 2× MSAA is intentionally not used.

Settings are exposed in a simple performance panel. The game measures frame times and can lower dynamic resolution automatically, but it must not change gameplay-driven visual information (for example, docking guides) with quality settings.

On WebGPU device loss:

- stop rendering and display a recovery panel;
- keep the management UI and network session alive if possible;
- reinitialize the device/canvas;
- regenerate GPU resources from CPU state and re-upload;
- if recovery fails, detach the 3D view while keeping planning and management available.

If WebGPU is unavailable at startup, the game offers a management-only mode with a 2D orbital map (Canvas2D/SVG) for flight information. Full 3D and manual visual docking require WebGPU. This is a real fallback, not an error page that locks players out of their Program.

### 19.8 Performance rules for the renderer

- Create pipelines, bind group layouts, samplers, and shader modules at startup or behind explicit loading screens. Never create a pipeline during a flight frame if it can be precompiled.
- Reuse buffers; avoid per-frame allocations in render paths.
- Batch by pipeline/material and use instancing; the game will never have the draw-call counts of an open-world engine, but a station with many modules can still add up.
- Avoid CPU readbacks in the frame loop.
- Use `requestAnimationFrame` for presentation and interpolate/extrapolate remote state; never block it on network or disk.
- Profile with GPU timestamp queries where available and with CPU traces, not just FPS counters.
- Keep shader variants rare and compile them into the binary. Runtime WGSL compilation creates long hitches.

---

## 20. Browser client architecture

### 20.1 Build and delivery

The client is a static web application:

- `index.html`, CSS, and a small TypeScript UI bundle;
- one or a few WebAssembly modules with JS glue generated by Emscripten;
- WGSL embedded into the WASM;
- a manifest with version and content hashes.

The build is a CMake/`emcmake` target plus a TypeScript build. CI produces hashed filenames for CDN caching. A service worker may cache static assets for faster repeat loads, but Program state is always fetched from the server. There is no offline campaign mode.

The web server must send COOP/COEP headers for the threaded build. A custom domain hosted for the game is the primary deployment. For self-hosted servers, the documentation provides the required headers and TLS setup.

### 20.2 The C++/TypeScript boundary

The TS UI and C++ client exchange two kinds of data:

1. **Commands and view models.** TS calls a small C ABI with command buffers; C++ returns view-model snapshots or acknowledgments. Large/rich data uses FlatBuffers or JSON strings for convenience; binary numeric telemetry uses shared-memory views.
2. **Live telemetry.** Time-critical data (flight state, time-warp state, input) is written to SharedArrayBuffer ring buffers by C++; the TS HUD reads or is notified at a safe frame boundary. The 3D HUD itself is drawn by C++/WebGPU, while text numbers use DOM overlays generated from the same state.

Rules for the bridge:

- no C++ exception crosses the ABI; errors are returned as codes and structured messages;
- memory ownership is explicit; JS never retains a raw pointer past a call;
- functions are batched per frame where practical, not called per object per field;
- C++ never calls into JS from worker threads;
- all mutable session/render state is owned by the main-thread WASM module;
- the UI cannot mutate the mirrored Program state directly, only send commands.

In the single-threaded fallback used when cross-origin isolation is unavailable, the live telemetry bridge switches from SharedArrayBuffer rings to copied C ABI buffers. The data shape is unchanged; only the transfer mechanism and threading level differ.

Example command path from TS to C++:

```ts
// UI code: gather form data, send a command, render a pending state
const cmd = encodeOrderVehicle({ blueprintId, quantity: 1, factoryId });
client.sendCommand(cmd);
```

C++ validates the local command shape, assigns a command ID, queues it for the transport, and returns immediately. The UI re-enables actions when a command result or Program event arrives. It does not assume success.

### 20.3 UI architecture

The UI is a TypeScript single-page application using a lightweight reactive component model (Preact/Solid-style, or plain web components if dependency constraints demand). It is organized by screens and feature modules:

- Dashboard, Orbital Map, Flight HUD, Design Bureau, Mission Planner, Stations, Finance, Contracts, Research, Astronauts, Program, Encyclopedia.
- Each feature module subscribes to the Program view model and re-renders on relevant changes only.
- The shell handles dialogs, notifications, keyboard shortcuts, focus management, and localization.
- The 3D canvas is one persistent element behind the UI; panels are overlay/sidebar elements and do not destroy the renderer.

The interface must be fully usable with DOM focus order. WebGPU is used for the spatial view, not for laying out paragraphs, tables, and buttons. This is important for accessibility, color/zoom settings, and development speed.

### 20.4 Boot sequence

1. Load HTML/CSS/JS shell. Show a branded loading state immediately.
2. Fetch the version manifest and check that the client can talk to the server's protocol/content version.
3. Instantiate the WASM module, with a progress bar for download and compilation.
4. Initialize WebGPU: request adapter, request device, configure canvas. If unavailable, enter management-only mode.
5. Initialize audio after user gesture, input bindings, and the job pool.
6. Authenticate and fetch the member's Program. Use a cached last snapshot for a fast preview if available, but clearly mark it as cached until the live snapshot arrives.
7. Join the Program session and receive the authoritative snapshot.
8. Preload/precompile pipelines and common ship/station materials. Generate initial meshes in the background.
9. Enter the Dashboard, with the 3D canvas ready for the Orbital Map.

If any step fails, the screen explains which step and provides a retry or diagnostic link. A version mismatch offers a reload, not a silent failure.

### 20.5 Client-side state management

Two state domains:

- **Authoritative Program view:** sequence-numbered events from the server. It includes everything needed to display the Program and predict local flight. It is never mutated by UI actions.
- **Local ephemeral UI state:** form values, selected object, camera pose, hover, open dialogs, pending commands. It can be optimistic for visual responsiveness, but it is reconciled with command results.

When a command result arrives, the client updates pending UI. When an event arrives, it applies to the Program view and notifies affected feature modules. When a snapshot arrives after reconnection, it replaces the entire Program view atomically; outstanding local commands are reconciled by ID.

### 20.6 Client-side prediction and planning

The client can run the core's planner and simulation:

- vehicle previews in the Design Bureau;
- Mission Planner porkchop/route previews;
- simulation mode;
- local-flight prediction;
- interpolation of coasting trajectories during warp (visual only).

These computations are labeled as previews until the server confirms them. A mismatch must have a clear cause—version mismatch, server-side state change, or a bug. The client's local flight prediction is always reconciled against authoritative snapshots; visual smoothing must never hide a docking/collision result.

### 20.7 Error handling and resilience

- **Network loss:** show a reconnecting banner, keep the last snapshot visible but clearly stale, and block mutating commands until resynced. Do not let the player believe a purchase succeeded while offline.
- **Slow network:** show command pending states; avoid duplicate submissions.
- **Server restart:** reconnect with exponential backoff, resync, and surface a Program event if a flight was interrupted.
- **Device loss:** recover 3D independently of the Program session.
- **WASM crash / out-of-memory:** show a crash screen with a reload path; the Program remains safe because it is server-side.
- **Stale client:** server rejects with a version code; UI displays "A new version is available" and loads it.

---

## 21. Server implementation and persistence

### 21.1 Server stack

The authoritative server is a native C++20 process built from the same core library as the client.

- **Language/runtime:** C++20 on Linux x86-64 and ARM64, CMake build, standard library plus a small set of audited dependencies.
- **Networking:** an asynchronous I/O library (Boost.Asio, or a comparably mature C++ WebSocket/TLS stack) for WSS sessions. TLS may terminate at the gateway; game nodes can speak plaintext WebSocket inside a private network, but self-hosted single-node deployments terminate TLS in the process or a reverse proxy.
- **Transport protocol:** WebSocket (RFC 6455) with binary frames. WebTransport is an optional listener using HTTP/3 when browser and operating environment support it.
- **Serialization:** FlatBuffers generated from shared schemas. JSON is used for content and human-authored specs.
- **Persistence:** PostgreSQL for durable snapshots, journals, accounts, memberships, ledger records, contracts, and audit logs. A small deployment may use a containerized PostgreSQL; managed PostgreSQL is recommended for production.
- **Authentication:** an OIDC/OAuth identity provider handles sign-in; the game's account service maps identity claims to a member. The game never stores passwords.
- **Observability:** structured logs, Prometheus-style metrics, OpenTelemetry-compatible traces, and crash reporting. Gameplay telemetry is opt-in.

The server deliberately avoids embedding a scripting engine in authoritative paths. Content is data plus a restricted, deterministic evaluator for contract/grant conditions. This reduces attack surface and makes behavior reproducible.

### 21.2 Process topology and routing

Processes:

1. **Gateway / session service.** Terminates TLS, authenticates WebSocket handshakes, enforces connection limits, and routes a connection to the node that holds the Program lease. It also exposes the small HTTPS API for account, Program, invitation, and support operations.
2. **Game node(s).** Host Program actors, flight rooms, and the job pool. A node can be drained: stop accepting new Programs, finish active flights at a safe boundary, and migrate them.
3. **Persistence workers.** May be part of each game node or a separate process, but writes for a Program must be ordered by its actor. Group commit and asynchronous snapshot compression happen here.
4. **Control/coordination store.** A small database-backed or etcd-backed service manages Program leases and node heartbeats. It prevents two nodes from running the same Program and enables failover.
5. **Static CDN/object storage.** Serves the web client and content manifests. No gameplay state.

The gateway routes by Program ID. Before accepting a game session, it obtains a lease for the Program on a node. If that node fails, the lease expires, another node loads the Program from the latest snapshot and journal, and clients reconnect and resync. Clients never connect directly to arbitrary nodes without a gateway-issued ticket. If a node loses or relinquishes a lease, its actor immediately stops ticking the Program, stops accepting commands, and closes or fences every session; clients receive a lease-loss code and reconnect through the gateway. A node that is unsure whether it still owns the lease must not broadcast events.

### 21.3 Persistence model

The persistent model is a **snapshot plus event journal**:

- a full Program snapshot is written at safe points (every N events, on session close, at chapter boundaries, and at flight checkpoints);
- state-changing events after the snapshot are appended to the journal with sequence numbers;
- the ledger, cap table, and other auditable transactions are also written in normalized tables for querying and reconciliation;
- recovery loads the latest snapshot and replays later journal events in order; if an inconsistency is detected, the Program is frozen and an alert is raised rather than serving corrupt state.

The snapshot is the authoritative source for mutable simulation state; the journal is both a recovery log and an auditable history. Event payloads are versioned schemas. A snapshot stores its sequence number, schema version, content version, solver version metadata, RNG state, and content hash.

For every strategic command that changes Program state—spending money, signing a contract or grant, committing a mission, scheduling a trajectory event, starting a transfer, or changing ownership—the server performs one database transaction that covers:

- the command idempotency record (unique command ID + result),
- the ledger entries,
- the event journal append (or snapshot update), and
- any normalized records required for that transaction.

Only after the transaction commits does the server broadcast the success event and acknowledge the command. If the transaction fails, the actor must not broadcast success or continue from the failed mutation: it discards the staged state and reloads from the last committed snapshot, or aborts the Program for recovery if the error indicates an unknown commit outcome. Flight inputs are not durable individually; flight-room checkpoints are written periodically and at operation boundaries. A server crash during a docking approach loses at most the work since the last checkpoint, never a partially applied capture.

Core tables (names illustrative):

| Table | Contents |
| --- | --- |
| `accounts`, `identities`, `sessions` | Authentication and account linkage. No game state. |
| `programs` | Program ID, name, content version, schema version, region, lease metadata. |
| `memberships` | Account, Program, roles, join state. |
| `program_snapshots` | Program ID, sequence, binary snapshot, checksum, created_at. |
| `event_journal` | Program ID, sequence, event kind, binary payload, timestamp. |
| `command_idempotency` | Program ID, command UUID, request hash, stored result, created_at; permanent for Program-state-changing commands. |
| `ledger_entries` | Immutable double-entry transactions with references. |
| `blueprints` | Spec, solver version, result hash, owner Program, revisions. |
| `contracts`, `grants` | Current obligations, due dates, milestones, and payment state. |
| `assets` | Optional normalized projection of vehicles/stations for support queries; snapshot remains canonical. |
| `invites`, `moderation_actions` | Social and safety records. |

Large binaries use compressed bytea or object storage. Ledger and membership operations are transactional and protected by constraints. No client-supplied monetary amount, mass, delta-v, or random seed is persisted as authoritative without server derivation.

### 21.4 Recovery and idempotency

- **Command IDs:** every strategic, Program-state-changing client command has a 128-bit UUID. The server records the ID, request hash, and result; a retry returns the recorded result. These idempotency records are retained for the life of the Program, not merely for a reconnect window. Flight input frames are not strategic commands: they use `session_epoch` and `command_sequence` fencing and are discarded on reconnect.
- **Session fencing:** the server issues a new session epoch at each connection. A command from an older epoch is rejected unless its UUID matches a recorded idempotent command (a legitimate retry). A reconnect never lets stale flight inputs or stale intents bleed into the new session.
- **Sequence numbers:** event sequence numbers increase by one per Program event. Clients detect gaps and request a snapshot. The database uses a unique constraint on `(program_id, sequence)`.
- **Checksums:** snapshots and journal segments are checksummed. A failed checksum prevents load and triggers recovery from an earlier snapshot plus journal.
- **Lease and session fencing:** a Program lease has an epoch, and the epoch increments whenever a node acquires the lease. Writes carry the epoch, and the database rejects a write from a stale owner. The same `program_epoch` appears in broadcasts; lease loss closes or invalidates old connections, new connections get a fresh session epoch, and clients discard broadcasts from an older epoch and resync when they see a newer one. This prevents a paused old node from overwriting a newer invocation or streaming stale events to clients.
- **Recovery checks:** after loading, the server verifies invariants: non-negative stocks, ledger balance, asset references, time monotonicity, event ordering, and no events before the snapshot sequence. A failure pauses the Program for operator inspection.
- **Migrations:** schema and content versions are forward-migrated at load time or pinned to the Program. Migrations are tested against fixtures from every supported old version.

### 21.5 Deployment and scaling

For the official service:

- a global load balancer and gateway per region;
- game nodes autoscaled by active Program count and CPU, not by registered accounts;
- Program actors loaded on demand and unloaded when no member remains connected;
- database connection pooling and read replicas for account/support queries (not for authoritative command writes);
- backups and point-in-time recovery;
- CDN for the web client and content archives.

Because Program time stops when nobody is online, idle Programs consume storage but no simulation CPU. Capacity is driven by concurrent sessions and active flight rooms. A node should report load so the coordinator can place new Programs on the least-loaded node. Long-lived Programs stick to a node until a session ends or a rebalance moves them.

For self-hosting:

- a single Linux container or binary plus PostgreSQL is enough for a few Programs;
- TLS/WSS through a reverse proxy or built-in TLS;
- an admin command to create accounts/invites if no external identity provider is configured;
- documented COOP/COEP headers and domain setup for the static web client;
- versioned releases with a database migration path, and an export/import tool for Program backups.

The official service may require a subscription to cover hosting; self-hosting and local development must remain possible. No gameplay advantage is sold.

### 21.6 Accounts, social systems, and moderation

The account service handles identity, sessions, Program invitations, and membership. The social layer adds:

- Program-level chat persisted with the Program log (or ephemeral if the Program chooses);
- member presence, time intent, and control seats;
- blocking, reporting, and invite revocation;
- Program directory (opt-in) for finding groups;
- moderation tools for chat reports and names; no access to other Programs' private state.

Voice chat, if offered, is a separate WebRTC service with explicit join/leave controls. It must not be required to play.

### 21.7 Live operations

- **Content updates:** new content versions are published to the CDN and referenced by hash. A Program pins a content version for its active session; migration happens at a safe boundary, never mid-docking. Clients learn the content hash at handshake and can fetch missing definitions.
- **Code deployments:** game nodes are drained, not killed, for minor releases. Programs migrate at session boundaries. Emergency fixes can be rolled out as new nodes; a Program is only moved when its lease ends.
- **Feature flags:** new systems can be disabled per environment. Balance changes are content, not code, wherever possible.
- **Support tools:** read-only inspection of a Program's mission log, ledger, and event journal with audit logging. Support staff cannot silently edit Program state; corrections go through server-side, logged administrative commands.
- **Backups and privacy:** encrypted backups, documented retention, personal data export/deletion. Chat logs have a defined retention policy.
- **Monitoring:** active Programs, tick p99, event queue depth, warp jump duration, database latency, snapshot failures, reconnects, desync requests, and crash-free sessions.

---

## 22. Testing, performance, and operations

### 22.1 Test pyramid

**Unit tests (native, fast):**

- vector/quaternion math, Kepler solver against known orbits, Lambert boundary conditions;
- rocket mass solver and stage-count trade examples;
- cost/reliability models;
- ledger double-entry invariants, contract payment rules, grant milestone checks;
- resource/ISRU stoichiometry and conservation;
- save/load round trips and migration fixtures.

**Property-based tests:**

- random valid vehicle specs produce feasible or clearly infeasible results, never NaN/negative mass;
- generated delta-v always meets the requirement plus reserve when feasible;
- warp advancement to time T never skips an event before T and always lands exactly on attention boundaries;
- market/ledger transactions conserve money and inventory;
- arbitrary sequences of commands and time intents leave the Program in a valid state.

**Simulation/golden tests:**

- a catalog of reference missions: LEO satellite launch, lunar orbit insertion, lunar landing, Mars transfer + capture, surface sample return;
- expected delta-v budgets and event timings within tolerance;
- deterministic re-simulation from a snapshot and command stream yields the same state.

**Integration tests (server, headless):**

- multi-client bots join, design, order, launch, warp, dock, transfer propellant, and reconnect;
- conflicting commands (two members spend the last M$ 10 at once) serialize correctly;
- a member joins during warp, gets 1×, and cannot be skipped past;
- a member disconnects during docking, auto-hold triggers, another member resumes;
- server crash and recovery from snapshot + journal loses no strategic command and no more than a checkpoint of flight state;
- Program lease fencing prevents split-brain.

**Browser end-to-end tests:**

- Playwright/CDP flows for sign-in, create Program, design rocket, order, launch, warp, and view reports;
- WebGPU rendering smoke tests with screenshots at reference camera positions;
- device-lost simulation, network detachment/reconnect, version mismatch;
- accessibility checks for keyboard navigation, focus, labels, and reduced motion;
- actual WebGPU performance on a GPU runner; headless/software adapters only for functional tests.

**Network and security tests:**

- fuzz the FlatBuffers decoder and command validator;
- authorization matrix: every role × every command, including forged entity IDs and out-of-scope Programs;
- rate limits, oversized messages, malformed frames, replay, and duplicate commands;
- load/soak with simulated 50–300 ms RTT and jitter; packet loss only matters for future datagram transport, but reconnect behavior is tested.

### 22.2 Determinism and reproducibility

Server behavior must be reproducible from an initial snapshot plus command/event stream, RNG seed, and a specified time-advance schedule. Tests inject a deterministic clock, run the same scenario with different worker counts and scheduling orders, and compare final state hashes. The client's prediction and simulation mode must be deterministic too, so players can share a blueprint and obtain the same computed result.

The only places where wall-clock time is allowed are transport timers, heartbeat timeouts, UI animation, and the pacing of fixed 1× clock quanta. These may affect *when* a fixed quantum or membership change is processed, but they must not choose game outcomes. Presence/membership changes that alter time intent are recorded; any timeout that changes Program state is a scheduled game-time event, not a wall-clock timer. Recovery uses the recorded snapshot, journal, and Program time, not re-measured real time.

### 22.3 Performance benchmarks

Every release candidate runs the following benchmarks:

| Benchmark | Scenario | Target |
| --- | --- | --- |
| Client frame | 1080p medium, one active station, 20 coasting vehicles, warp 1× | 60 fps on reference integrated GPU; main thread < 8 ms |
| Client frame | LEO surface/station view with high particle count | 60 fps on reference discrete GPU; 30 fps low tier |
| Start/load | Cold cache to usable Dashboard | < 5 s typical; < 10 s slow 3G-ish |
| Program join | Large Program (hundreds of assets) from snapshot | < 10 s |
| Warp jump | 1 game year with 50 coasting missions and 3 production sites | < 150 ms Program CPU |
| Flight room tick | Docked station + two vehicles, 8 members | < 2 ms CPU p99 |
| Active Programs per node | 2 vCPU/4 vCPU test node, mixed idle/active sessions | Record and use for capacity planning |
| Generator | Typical vehicle spec, server | < 50 ms p99; client preview < 100 ms |
| Order/transfer | 1000 actions with persistence group commit | p99 latency acceptable for UI; no lost/duplicated ledger entries |
| Recovery | Kill node in active docking | No corrupted state; ≤ last checkpoint of flight progress lost |

These numbers are targets, not published promises. Benchmarks run in CI on fixed hardware profiles and in a nightly GPU job. A change that exceeds a threshold by more than an agreed tolerance fails the release gate.

### 22.4 CI/CD and release gates

The pipeline:

1. Build server and WASM in debug and release profiles; run formatting/lint/static analysis.
2. Run native unit/property/integration tests with ASan/UBSan and (where possible) TSan.
3. Run WASM tests in a headless browser; verify cross-origin isolation and threaded build.
4. Run Playwright functional tests with a software or GPU adapter. Run GPU screenshots/performance nightly on dedicated runners.
5. Build container images, sign artifacts, generate SBOM, and scan dependencies.
6. Deploy to staging; run multiplayer scenario bots and server load tests.
7. Canary a small fraction of traffic; observe tick p99, errors, and reconnect rates before full rollout.

Release gates include zero known critical authorization bugs, a passing save/migration fixture suite, no protocol-breaking changes without a version bump, and a clean restore-from-backup drill.

### 22.5 Observability and incident response

Server metrics should include:

- active Programs, connected members, and active flight rooms;
- Program tick latency and event queue depth;
- warp jump duration and number of events processed;
- command latency by type, rejection rates, and idempotency hits;
- snapshot size and write duration, database latency, connection pool saturation;
- WebSocket reconnect rate and client version distribution;
- crash/oom counts and lease failover events.

Client telemetry (opt-in) includes frame-time histograms, GPU/device class, load times, WASM memory, and crash metadata. Traces correlate client command IDs with server events and mission logs without storing chat content by default. On-call runbooks cover database failover, stuck Program leases, runaway warp jobs, corrupted snapshots, and content-version rollback.

---

## 23. Implementation roadmap and risks

### 23.1 First implementation milestone: one rocket, one orbit, one server, one client

Do not start with time warp, a station economy, the Moon, or a docking system. Build the smallest loop that proves the distinctive parts of the game can work together:

> **Rocket specification → generated vehicle → launch from Meridian Base → a real LEO orbit → save and reload at 1×.**

Do it in this order:

1. **C++ launch core.** Implement `VehicleSpec → GeneratedVehicle` for two or three engine families, one to three stages, and a payload/delta-v requirement. Include the closed-form stage mass solve, cost estimate, and native unit tests. This is the first code that should exist, because it is the heart of the design and is easy to test without a browser.
2. **One Earth orbit.** Add a two-body Earth model and a 200 km circular LEO destination. A launch abstraction converts the design's performance into an orbit insertion; there is no atmosphere, landing, Moon, or patched conic yet.
3. **A fixed 1× clock.** The Program actor advances at one real second per game second. There is no warp, no time intent, no decision-gate horizon, and no multi-day objective. A satellite launch and a short coast are enough to validate the loop.
4. **The smallest browser surface.** A Design Bureau form with payload mass, required delta-v, engine family, stage count, and design priority; a generated 3D rocket view; an orbital map with Earth and the resulting orbit. Use WebGPU for the 3D view and the existing C++/WASM toolchain.
5. **The authoritative server path.** The browser talks to the native server over WSS for `DesignVehicle`, `OrderVehicle`, and `Launch`. There is one developer account, one Program, and no roles or invitations UI yet. Save the Program on launch and reload it after a page refresh and a server restart.

**Done when:** a developer can enter a rocket spec in the browser, see a generated rocket, order and launch it from Meridian Base, watch it reach LEO at 1×, and find the same Program state after a reload and a server process restart. The native solver tests pass, the server re-generates the blueprint and agrees with the client, and no time-warp code is required.

**Deliberately out of scope:** time warp, shared-time consensus, decision gates, orbital stations, docking, refueling, ISRU, tourism, finance, contracts beyond a single hard-coded test, crew, the Moon, Mars, and the belt. Automated tests may jump a *test clock* to exercise long simulations; that is a developer tool, not a player feature.

This milestone is the bridge between Phase 0's technical spikes and the Phase 1 vertical slice. Once it works, adding contracts, stations, multiplayer membership, and time warp becomes additive rather than foundational.

### 23.2 Phases

The timeline below is an order-of-work estimate for a small experienced team, not a commitment. Scope per phase is intentionally narrow. Time warp is deliberately deferred: Phase 0 and Phase 1 run at 1× only, and warp, attention gates, and time-intent consensus enter in Phase 2.

**Phase 0 — Technical spikes (roughly 4–6 weeks).**  
Prove the four riskiest assumptions for the first slice:

1. Extend the Aether Drift renderer with a procedurally generated two-stage rocket and a small station module, with camera-relative positioning.
2. Implement the vehicle mass solver for a few vehicle classes and verify hand calculations.
3. Implement a fixed-step 1× two-body Earth orbit and launch-insertion model in `ascent-core`. Do not build the warp scheduler yet.
4. Connect two browser clients to a native server, share a Program at a fixed 1× clock, and verify snapshot/reconnect. Do not build warp consensus or docking yet.

**Exit criteria:** all four demos run; the rocket solver produces a feasible lunar lander and an Earth launch vehicle; a single Program supports two connected clients at 1× with snapshot/reconnect. These demos feed the first milestone in 23.1.

**Phase 1 — Warp-free LEO vertical slice (roughly 2–3 months).**  
A two-to-four-player Program starts at Meridian Base, designs and launches its first rocket, completes a satellite contract, flies a crewed orbital flight, and places the first station core in orbit. Include the Program dashboard, Design Bureau, Mission Planner, orbital map, base operations, basic ledger, save/reload, and the native server, all on a fixed 1× clock. Do not add time warp, docking, station habitation, tourism, or multi-day occupancy objectives.

**Exit criteria:** two players can complete the first satellite launch and crewed LEO flight, then place a station core, within one to two 60–90 minute sessions without developer intervention; no gameplay path requires warp; no money/resource duplication in a scripted conflict test; server restarts recover; 60 fps at 1080p medium on a reference integrated GPU.

**Phase 2 — Orbital station and time-control alpha (roughly 3–5 months).**  
Add time warp and its supporting rules: decision gates and attention events, time-intent consensus, away/pause behavior, warp-to-next-event, and safe handling of offline or away members. Add docking, station outfitting, life support and habitation, 30-day occupancy, LEO tourism, the Meridian Station grant chain, the first propellant depot and orbital propellant transfer, 8-player support, finance, and venture capital.

**Exit criteria:** two players can complete the Meridian Station grant chain using warp, including a 30-day occupancy; docking works at 150 ms RTT; all time-control invariants and multi-client warp tests pass; an 8-player soak test passes 8 hours with disconnects and crashes; all attention-event paths are represented in UI and tests.

**Phase 3 — Cislunar alpha (roughly 4–6 months).**  
Moon, lunar orbit insertion, landing/ascent, ISRU, cryogenic transfer, lunar station construction, tourism expansion, orbital refueling, larger vehicles, and content pipeline. Add the Moon's patched-conic geometry and landing profiles.

**Exit criteria:** a crewed lunar round trip and a lunar propellant delivery mission are playable; ISRU closes a useful part of the propellant loop; time-warp and time-control systems are exercised by lunar transfers and long-duration missions; save migrations and backups tested.

**Phase 4 — Mars beta (roughly 4–6 months).**  
Transfer windows, Mars orbit/surface sites, long-duration life support, radiation/crew health, EDL kits, Mars ISRU, VC, loans, market model, insurance, grants, and early settlement population. Add mission simulation mode and Flight School. Test solvability and balance with scripted campaigns.

**Exit criteria:** an unscripted team can complete an uncrewed Mars sample return and a crewed Mars landing/return in a multi-session campaign; balance runs show no dominant strategy and acceptable failure/bankruptcy rates; a multi-year warp jump works; save migrations and backups tested.

**Phase 5 — Belt, polish, and 1.0 (roughly 4–5 months).**  
Belt campaign and endgame content completion, onboarding, accessibility, localization foundations, performance, security review, moderation/support tooling, hardening/load tests, and launch operations.

**Exit criteria:** launch content table complete; go/no-go balance review; security and privacy review; disaster-recovery drill; final hardware benchmarks; external playtest feedback shows the first-hour loop works without a developer present.

### 23.3 Team shape

An initial team of roughly 8–12 people is realistic for scope:

- technical director / simulation architect;
- 2 gameplay/simulation engineers (orbits, planner, economy);
- 1–2 renderer engineers (WebGPU, procedural geometry);
- 1–2 server/network engineers (actors, persistence, transport);
- 1 frontend engineer (TypeScript UI, accessibility);
- 1 technical artist (procedural primitives, materials, visual effects);
- 1 game designer/economist (systems, balance, content);
- producer/QA (and community/ops later).

The most dangerous staffing gap is treating multiplayer and time control as one person's side task. Persistence and client prediction are core engineering from Phase 0. The shared-clock and warp subsystem should have a named owner from Phase 2, when it enters, rather than being bolted on in beta.

### 23.4 Risk register

| Risk | Why it matters | Mitigation | Early warning |
| --- | --- | --- | --- |
| **Time control frustrates players** | One member holding 1× can stall a session; constant prompts are annoying. | Keep warp out of Phase 0–1; prototype the rules at the start of Phase 2 before building long-duration content; explicit blocker UI; away status; lead times; `warp_next` unanimity; auto policies. | Sessions where one player repeatedly blocks time; "annoying" comments in Phase 2 playtests. |
| **Scope explosion** | The solar system, economy, and colony systems can grow forever. | Must/Should/Could cuts; fixed launch scope; phase exit gates; no outer planets at 1.0. | Roadmap items slipping more than one phase; content counts growing during beta. |
| **Browser GPU performance** | Procedural planets/vehicles and many effects may not hit 60 fps on integrated GPUs. | Quality tiers; target hardware early; LOD/instancing; budget-driven tests; 2D map mode. | Frame-time p99 over budget on reference hardware for two consecutive builds. |
| **WebGPU availability/device loss** | Supporting browsers/GPU drivers may vary. | Management fallback; device-lost recovery; minimum feature detection; test on major browsers. | Cannot recover from device loss; fallback mode unusable. |
| **Rocket generator produces implausible or opaque designs** | It is the central novelty; if results look wrong or cannot be explained, the fantasy collapses. | Hand-checked examples; visible mass budget; no hidden constraints; explain infeasibility; test against reference cases. | Players ignore the design details and just pick "optimal"; support questions about costs/masses. |
| **Networked docking feels sluggish** | Latency could make the signature skill frustrating. | Local prediction, interpolation, assists, wide capture envelopes, WSS baseline, possible WebTransport. | A 150 ms simulated link makes docking performance much worse than 20 ms in playtests. |
| **Economic imbalance or dominant strategy** | A single money printer makes the rest of the game irrelevant. | Headless balance simulations; finite demand; anti-exploit rules; multiple strategies; telemetry. | One income source dominates; players skip progression with a loop. |
| **Persistence bugs** | Losing a Program or duplicating money destroys trust. | Idempotency, double-entry ledger, snapshot+journal, invariants, backup drills, lease fencing. | Any unexplained ledger discrepancy; reconnect/snapshot bug. |
| **Content production** | A solar system and economy need many definitions and events. | Data-driven content; procedural visuals; small launch scope; templates and modular grants. | Contract/grant authors are still hand-writing UI code or one-off objects. |
| **Onboarding complexity** | Orbital mechanics, finance, and time warp at once can overwhelm. | Introduce them in sequence: 1× LEO first, warp when long-duration objectives arrive; assisted mode, flight school, tutorial missions, progressive disclosure, encyclopedia. | High tutorial drop-off; new players stuck at first lunar transfer. |
| **Hosting cost** | Persistent Programs and multiplayer servers are real infrastructure. | Programs consume CPU only while active; idle unload; self-host option; capacity planning. | Cost per concurrent session above plan for two months. |

### 23.5 What to prototype after the first milestone

Once the first slice is stable, build these five prototypes. None requires time warp:

1. **A shared 1× Program session.** Two clients, one Program, an authoritative server clock, snapshots, reconnect, and a clean command conflict test. There is no warp, time-intent voting, or decision-gate UI.
2. **A docking you can fly with a friend.** Two clients, one Program, 60 Hz authoritative local physics, 20 Hz snapshots, prediction, and a 1× clock at simulated 150 ms RTT.
3. **A station you can grow.** A docking port accepts a generated module; resource and power stats update; the station survives save/reload.
4. **A blueprint you can trust.** A share code plus technology state produces the same solver result, geometry hash, and performance on two clients, and the server accepts only the matching submission.
5. **A Program that survives a crash.** Kill the game node during a session; the Program reloads from snapshot plus journal with no duplicated money or lost strategic command.

These prototypes test the core thesis before time control is added. If they are fun and technically sound, most of the rest is content, economy, and polish. If they are not, no amount of planets will fix the game.

Time warp, attention gates, decision-gate UI, and warp-dependent content are deliberately not in this set. They are prototyped at the start of Phase 2, once the 1× launch loop, session, docking, persistence, and generator are stable.

### 23.6 Scope-cut order

When schedule pressure hits, cut in this order:

1. Outer planets and moons.
2. Cross-Program markets and social features.
3. Voice chat.
4. Low-thrust fleet automation and nuclear thermal.
5. Tourism beyond LEO and lunar flybys.
6. The belt campaign.
7. Advanced automation/standing orders.

Cutting the belt campaign is a formal scope change: it becomes the first post-launch expansion and the 1.0 endgame narrows to the Moon and Mars. It should be a conscious decision, not a silent schedule slip.

Do not cut:

- server authority and crash-safe persistence;
- the shared-clock/warp rules and their UI;
- procedural vehicle generation;
- docking and orbital refueling;
- the core financial loop (at least grants, satellite contracts, and one recurring revenue stream);
- onboarding or a viable Assisted mode.

Deferring time warp to Phase 2 is a sequencing decision, not a scope cut. It remains a required launch feature and is deliberately absent from the first milestone and Phase 1.

### 23.7 Definition of success

The game succeeds when a group of friends can sit down, open a browser, and within a few minutes be arguing about whether to spend the treasury on a lunar propellant plant or a better engine, then fly the resulting mission together—and when one of them says, "Wait, don't warp yet, I'm docking," the game understands.

If the Program survives, the Moon gets a station, a Mars window gets planned, and the final flight report reads like something the group actually built, the core design has done its job.

---

# Appendices

## A. Glossary

| Term | Meaning in this document |
| --- | --- |
| **Program** | A persistent cooperative campaign and its organization. The unit of ownership, multiplayer, and saving. |
| **Member** | A player account belonging to a Program. |
| **Astronaut** | An NPC employed by the Program; not a player avatar. |
| **Attention event** | A scheduled moment at which time warp stops so a human can decide or confirm something. |
| **Autonomy** | A settlement's degree of independence from Earth for life support, food, propellant, power, manufacturing, health, and local economy. |
| **Blueprint** | A named vehicle or facility specification plus its generated performance, cost, and geometry recipe. |
| **Burn** | A firing of engines to change velocity. |
| **C3** | Characteristic energy of a hyperbolic departure, equal to \(v_\infty^2\) (with units of km²/s²). |
| **Cap table** | The record of who owns what percentage of the Program and on what terms. |
| **Command policy** | Whether a planned event executes automatically, stops for review, or holds. |
| **Delta-v** | Change in velocity; the main currency of mission planning. |
| **Depot** | A station or stack whose primary purpose is storing and transferring propellant. |
| **EDL** | Entry, descent, and landing equipment/kit that reduces propulsive landing requirements on bodies with atmospheres. |
| **Flight room** | A real-time, 60 Hz simulation context for manual burns, docking, or landing. |
| **Game time** | Authoritative Program time; frozen when no member is connected. |
| **ISRU** | In-situ resource utilization: making water, propellant, oxygen, or materials from local resources. |
| **Lambert problem** | The boundary-value problem of finding an orbit that connects two positions in a specified time. |
| **Legacy Score** | End-of-campaign score combining colonization progress and founder ownership. |
| **M$** | Millions of in-game dollars. |
| **Patched conics** | An orbital model that treats a craft as being in a two-body orbit around one body at a time, switching at sphere-of-influence boundaries. |
| **Porkchop plot** | A grid of transfer options showing departure/arrival delta-v and time of flight. |
| **Program actor** | The server-side, single-writer simulation object that owns a Program's mutable state. |
| **SOI** | Sphere of influence: the region around a body where its gravity is treated as dominant. |
| **Solver version** | The versioned vehicle-generation algorithm that produced a blueprint. |
| **Time intent** | A member's current requested warp rate, pause, `warp_next`, or `away` status. |
| **\(v_\infty\)** | Hyperbolic excess velocity; the speed relative to a body after escaping its gravity well. |

---

## B. Formula sheet

### Rocket performance

Rocket equation:

\[
\Delta v = I_{sp}\,g_0 \ln\!\left(\frac{m_0}{m_f}\right)
\]

Stage propellant with structural coefficient \(k\) and engine mass \(e\):

\[
m_p = \frac{(R-1)(P+e)}{1+k-Rk},\qquad
R = e^{\Delta v/(g_0 I_{sp})}.
\]

Thrust-to-weight ratio:

\[
TWR = \frac{T}{m_0 g_{local}}.
\]

Burn time:

\[
t_b = \frac{m_p g_0 I_{sp}}{T}.
\]

Bulk propellant density for an oxidizer-to-fuel mass ratio \(r\):

\[
\rho_{bulk} = \left(\frac{r}{1+r}\frac{1}{\rho_{ox}}+
\frac{1}{1+r}\frac{1}{\rho_f}\right)^{-1}.
\]

### Orbits

Vis-viva:

\[
v^2 = \mu\left(\frac{2}{r}-\frac{1}{a}\right).
\]

Circular velocity and escape velocity:

\[
v_c = \sqrt{\frac{\mu}{r}},\qquad
v_e = \sqrt{\frac{2\mu}{r}}.
\]

Kepler's equation and mean motion:

\[
M = E - e\sin E,\qquad n=\sqrt{\frac{\mu}{a^3}}.
\]

Sphere of influence (approximation):

\[
r_{SOI} \approx a\left(\frac{m}{M}\right)^{2/5},
\]

or the Hill-sphere form for a more conservative moon estimate:

\[
r_H \approx a(1-e)\left(\frac{m}{3M}\right)^{1/3}.
\]

Hohmann transfer between circular orbits \(r_1\) and \(r_2\):

\[
\Delta v_1 = \sqrt{\frac{\mu}{r_1}}
\left(\sqrt{\frac{2r_2}{r_1+r_2}}-1\right),
\]

\[
\Delta v_2 = \sqrt{\frac{\mu}{r_2}}
\left(1-\sqrt{\frac{2r_1}{r_1+r_2}}\right).
\]

Plane change at speed \(v\):

\[
\Delta v = 2v\sin\left(\frac{\Delta i}{2}\right).
\]

Hyperbolic excess speed:

\[
v_\infty = \sqrt{v^2-\frac{2\mu}{r}},\qquad
C_3 = v_\infty^2.
\]

Departure speed at a hyperbolic periapsis \(r_p\):

\[
v_p = \sqrt{v_\infty^2+\frac{2\mu}{r_p}}.
\]

Lambert's problem has no simple closed form here; the implementation uses a universal-variable or Izzo-style solver, verified against boundary conditions and reference trajectories.

### Economy and scoring

Market midpoint:

\[
P_{mid} = P_{ref}\left(\frac{S_{ref}}{S}\right)^\alpha.
\]

Series reliability (independence approximation):

\[
P_{success} = \prod_i (1-p_i),
\]

where \(p_i\) is a component's failure probability for the relevant interval. The game uses correlated and heritage-adjusted versions of this model, but the interface shows a single estimate and confidence range.

Ledger invariant:

\[
\sum_{\text{entries in a transaction}} \text{debit} - \text{credit} = 0.
\]

Legacy Score:

\[
\text{Legacy} = \text{Colonization Index} \times
(0.5 + 0.5 \times \text{founder equity fraction}).
\]

---

## C. Data and protocol sketches

### C.1 Vehicle specification example

This JSON is illustrative; production schemas will be generated and versioned.

```json
{
  "schema": 1,
  "archetype": "lander",
  "name": "Aster Lunar Lander",
  "origin": "earth_leo",
  "profile": {
    "legs": [
      { "from": "earth_leo", "to": "moon_surface", "delta_v_m_s": 6400,
        "landing": { "site": "shackleton_rim", "edl_kit": false } }
    ]
  },
  "payload": {
    "mass_kg": 2500,
    "diameter_m": 2.4,
    "height_m": 4.1,
    "crew": 0,
    "docking_ports": [ { "class": "standard", "count": 1 } ]
  },
  "propulsion": {
    "stage_count": 2,
    "engine_family": "methalox_sc",
    "propellant": "methalox",
    "parallel_boosters": "none",
    "reusable": false
  },
  "constraints": {
    "min_twr_at_landing": 1.2,
    "max_acceleration_m_s2": 15,
    "max_diameter_m": 4.0,
    "cost_ceiling_musd": 90,
    "priority": "cost"
  },
  "reserve_fraction": 0.05,
  "presentation_seed": 17381
}
```

The lander is delivered to LEO by a separate launch vehicle blueprint; this example illustrates distributed lift and orbital assembly. Its Earth launch vehicle would be generated in a separate spec.

### C.2 Blueprint result example (abbreviated)

```json
{
  "blueprint_id": "bp:61a0c3d6...",
  "solver_version": "1.0.0",
  "spec_hash": "9f2c...",
  "mass": {
    "payload_kg": 2500,
    "propellant_kg": 24149,
    "dry_kg": 3132,
    "gross_kg": 29781
  },
  "performance": {
    "delta_v_capability_m_s": 6720,
    "required_delta_v_m_s": 6400,
    "reserve_m_s": 320,
    "stages": [
      { "index": 1, "delta_v_m_s": 3360, "propellant_kg": 18592, "dry_kg": 2287 },
      { "index": 2, "delta_v_m_s": 3360, "propellant_kg": 5557, "dry_kg": 845 }
    ]
  },
  "cost_musd": 52.4,
  "reliability": { "estimate": 0.93, "low": 0.87, "high": 0.97 },
  "geometry_seed": "geo:b0f1..."
}
```

The numbers are rounded illustrative outputs of the simplified staged mass model, not validated performance predictions. Stage dry mass includes engine mass. The UI links every number back to its source: mass model, engine family, required delta-v, or cost item.

### C.3 Flight input frame

```text
FlightInput {
    sequence: uint32
    room_id: uint64
    tick_hint: uint32
    translation: vec3f       // target-relative, -1..1
    rotation: vec3f          // pitch/yaw/roll torque request, -1..1
    throttle: float32        // 0..1
    engine_mask: uint32
    rcs_mode: uint8          // off, translation, rotation, both
    stage_request: uint8
    flags: uint8             // focus, permit request, abort, etc.
}
```

### C.4 Flight snapshot

```text
FlightSnapshot {
    room_id: uint64
    server_tick: uint64
    processed_input_sequence: uint32
    own_state: FlightBodyState
    other_bodies: [FlightBodyState]
    resources: ResourceSnapshot
    ports: [PortState]
    seats: [SeatState]
    operation: uint8           // burn, docking, landing, coast
}

FlightBodyState {
    body_id: uint64
    position_m: vec3d          // target-relative, double in protocol
    velocity_m_s: vec3d
    orientation: quatf
    angular_velocity: vec3f
    mass_kg: float64
}
```

The actual wire format uses FlatBuffers and fixed-size structs; this notation is for clarity.

---

## D. Content definition examples

Content should be data-driven and validated. These examples show the shape, not final values.

### D.1 Engine family

```json
{
  "id": "methalox_sc",
  "display_name": "Methalox staged combustion",
  "propellant": "methalox",
  "technology": "methalox_staged_combustion",
  "isp_vacuum_s": [350, 365],
  "isp_sea_level_s": [320, 335],
  "thrust_per_engine_mn": [0.5, 2.5],
  "engine_twr": 120,
  "min_throttle": 0.4,
  "restarts": 5,
  "reusable": true,
  "human_rating_complexity": 1.15,
  "cost_per_engine_musd": [4.0, 14.0],
  "notes": "Restartable, reusable, Mars-compatible."
}
```

### D.2 Site

```json
{
  "id": "shackleton_rim",
  "body": "moon",
  "display_name": "Shackleton Rim",
  "latitude_deg": -89.7,
  "longitude_deg": 129.0,
  "terrain": "polar_crater_rim",
  "landing_difficulty": 0.65,
  "sunlight_fraction": 0.83,
  "surface_temperature_k": [95, 230],
  "resources": {
    "water_ice_fraction": 0.045,
    "metal_fraction": 0.12
  },
  "survey_required": true,
  "starting_visibility": "known_to_exist"
}
```

Coordinates and resource fractions are illustrative; the site definitions must be reviewed by a science consultant or clearly presented as fictionalized.

### D.3 Contract template

```json
{
  "template": "leo_sso_launch",
  "customer": "orbital_telecom",
  "requires": {
    "payload_mass_kg": [1000, 1800],
    "orbit": { "periapsis_km": 550, "apoapsis_km": 550, "inclination_deg": 97.6 },
    "min_reliability": 0.80,
    "max_deadline_days": 120
  },
  "payment": {
    "upfront_fraction": 0.25,
    "on_orbit": 0.55,
    "on_acceptance": 0.20,
    "late_penalty_fraction_per_day": 0.01
  },
  "reputation": { "min_reputation": 20, "prestige_reward": 1 },
  "expires_days": 10
}
```

### D.4 Grant milestone

```json
{
  "grant": "lunar_ice_demonstration",
  "milestones": [
    { "id": "polar_landing", "condition": "asset.landed(site=shackleton_rim, mass_kg>=200)" },
    { "id": "water_stored", "condition": "site.resource(water_kg) >= 500" },
    { "id": "propellant_made", "condition": "site.resource(lox_kg + lh2_kg) >= 100" }
  ],
  "payment_musd": [30, 60, 90],
  "deadline_days": 540,
  "eligibility": { "prestige_min": 25, "site_surveyed": true }
}
```

---

## E. Open design questions

These are the questions worth resolving before or during Phase 0–1. The recommended default is shown for each.

1. **Program size.** Eight members is the current target. Is 12 better for social dynamics without making time consensus painful?  
   *Bias: launch with eight, benchmark 12 for the beta.*

2. **Offline progression.** Time freezes when nobody is online. Should automated cargo run at a slow rate while the Program is empty, or is "nothing happens while you sleep" the better social contract?  
   *Bias: freeze time. It avoids surprise losses and makes co-op scheduling simple.*

3. **Cross-Program play.** Should there be an asynchronous shared market, shared contracts, or blueprint/leaderboard features?  
   *Bias: leaderboards and share codes at launch; no shared economy until the core loop is proven.*

4. **Automation and manual flight.** How much manual docking and landing should be required in Campaign mode? The design assumes assists are strong and optional.  
   *Bias: manual is never mandatory for progression; it is a skill expression and a way to reduce autopilot risk/cost.*

5. **Crew death and failure severity.** Should Campaign allow permanent crew death? What is the default?  
   *Bias: yes, but rare, warned about, and affected by difficulty. A "no deaths" mode is a first-class option.*

6. **Permanent failure vs. checkpoints.** Is a hardcore no-rollback mode enough, or do groups need unanimous checkpoints?  
   *Bias: Simulation mode plus run-time abort/rescue; no mid-campaign rollback in Campaign.*

7. **Low-thrust and nuclear propulsion.** They add strategic depth but require a second trajectory tool. Are they launch-critical?  
   *Bias: not launch-critical; design the data path for thrust arcs now, ship chemical-only 1.0 if needed, add electric/nuclear in a content update.*

8. **N-body and Lagrange points.** Do dedicated players need halo orbits or low-energy transfers?  
   *Bias: no at launch. Patched conics are enough for the intended campaign and are consistent with the time-warp architecture. Consider a specialized "high-fidelity trajectory" mode post-launch.*

9. **Generated landing/launch sequences.** Should launches remain cinematic, or should players be able to fly the atmospheric insertion?  
   *Bias: cinematic launch with failure decisions; manual terminal descent for landings, autopilot optional. This protects the "no aerodynamics" scope.*

10. **Single-player offline.** Should solo Programs run locally without a server, or always through the hosted service?  
    *Bias: always through the authoritative server for Campaign; a local server package can serve offline/community play for players who want it.*

11. **Modding and user content.** Blueprint share codes and scenario data are easy; arbitrary vehicle meshes and scripts are not.  
    *Bias: data-only mods and user-authored scenarios after launch. No client code mods in official multiplayer.*

12. **Monetization and hosting.** Buy-to-play plus optional subscription for cloud Programs?  
    *Bias: premium purchase plus a low-cost subscription for hosted co-op Programs after a trial; cosmetic packs only. Self-hosting is available but not required to enjoy the game.*

13. **Financial scoring.** Is founder equity the right multiplier for Legacy? It makes venture capital a meaningful trade-off but can feel punitive to players who needed it to finish.  
    *Bias: keep the multiplier but make it modest and show projected effects before accepting a term sheet.*

14. **The "lunar economy" as an independent entity.** Should NPC lunar operators act autonomously—mining, consuming, and competing—or should the market be an abstract set of prices?  
    *Bias: start with price-level NPC supply/demand and visible traffic; add persistent NPC operators only if they can be made legible and useful to gameplay.*

Resolving these questions is part of the design work of Phase 0, not a prerequisite for this document. Each should be answered with a concrete prototype, playtest, or simulation where possible—not by a meeting alone.
