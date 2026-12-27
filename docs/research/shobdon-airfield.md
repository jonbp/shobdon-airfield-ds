# Shobdon Airfield (EGBS): research notes

Researched 24 December 2026 for *Shobdon Airfield DS*. The full dataset, with coordinates and a source for every item, is in `data/research/shobdon.json`. This is game reference material, not for real navigation.

**[S]** means sourced. **[E]** means estimated. No source gives building heights, so every height is an estimate from photos or building type.

## Layout

- The runway runs almost east-west (true bearing 082.7/262.7) and falls about 4.8 m from west to east. [S]
- **Every airfield building is on the north side**, 130-280 m north of the runway centreline, from the middle of the runway to its eastern end. [S]
- From south to north: microlight strip, asphalt runway, glider strip, grass taxiway, grass parking, perimeter track, buildings, caravan site, orchards. [S]
- The control tower is 172 m north of the centreline and 512 m along from the 08 threshold, just east of the mid-point. [S]
- The modern runway is a narrow dark strip in the middle of a much wider slab of broken, stained WW2 concrete, about 1,470 x 94 m. This is the airfield's most recognisable feature from the air. [E, measured from 2023 imagery]
- South of the runway there are fields, a tree-edged quarry lake, poultry sheds and the large grey Kingspan factory.

## Runways

| | Asphalt 08/26 | North grass 08/26 | South grass 08/26 |
|---|---|---|---|
| Size | 836 x 18 m [S] | 810 x 30 m [S] | 308 x 21 m [S] |
| Main use | Powered aircraft | Gliders and tug, some powered | Microlights |
| 08 threshold | 52.241186, -2.887308 [S] | 52.241706, -2.887714 [E] | 52.240969, -2.883517 [E] |
| 26 threshold | 52.242139, -2.875164 [S] | 52.242630, -2.875937 [E] | 52.241321, -2.879043 [E] |
| Elevation 08 / 26 | 317.0 / 301.3 ft [S] | 317 / 302 ft [E] | 312 / 307 ft [E] |
| Licensed | Yes (08 not at night) | No | No |
| Lights | Low-intensity edge, green threshold, red end | None | None |

- **Approach lights:** APAPI on 26 only, left side, 3.5 degrees. [S]
- **Displaced thresholds:** none listed. The AIP gives 799 m for take-off and 836 m for landing.
- **Asphalt markings:** white 08 and 26 numerals, end lines, edge lines and centreline dashes (about 30 m on, 30 m off). There are no threshold bars. [E, from imagery]
- **North grass markings:** white numerals, L-shaped corner marks and side boards. A white arrow sits west of the 08 end. [E, from imagery]

### Where sources disagree

| Topic | Conflict | Used here |
|---|---|---|
| North grass length | AIP chart, Pooleys and AFE: 810 m. Wikipedia: 940 m. UK Airfield Guide: 815 x 25 m (2018) | **810 m.** The corner marks measure 811 m apart in 2023 imagery |
| Runway numbers | A 2016 photo and the CIX sheet use 09/27 | **08/26**, as in the AIP and painted on the runway |
| WW2 runway width | UK Airfield Guide: 46 m. Airfield history page: "triple width" | **About 94 m**, measured |
| Rowe Ditch distance | AIP: about 0.5 nm west of 08. Charts: about 0.8 nm | Charts |
| Overhead join | AIP: not below 1,500 ft on the dead side. AFE adds: join at 2,000 ft | Both; they fit together |
| WW2 unit | Airfield history, ABCT and UK Airfield Guide: 5 GTS from 1942. Wikipedia: 1 GTS from 1943 | **5 GTS** |

## Structures

Positions and footprints are from OpenStreetMap unless marked *traced* (from May 2023 imagery).

| Structure | Size (m) | Height [E] | Looks like |
|---|---|---|---|
| Main hangar | 73 x 35 | 12 | WW2 shed, low gable, big sliding doors facing west, on a rail that sticks out on both sides. Off-white and grey walls. Roof in three bands: rust, dark grey, white. Probably an RAF T2 [E] |
| Clubhouse and Hotspur Cafe | 35 x 8 | 3.9 | **WW2 Nissen-type hut**, black curved roof, white ends, white dormer windows along the south side. West end: two windows and a black porch. East end: one window. A stove pipe, a vent and two tall aerial masts |
| Control tower | 5 x 4 | 7 | Narrow dark base, wider teal cab leaning outwards, roof rising to the south, balcony, yellow runway number boards, aerials |
| Low building by the tower | 15 x 6 | 3.2 | Dark timber, pale grey roof. Use unknown |
| Gliding club cabin | 8 x 4 | 2.7 | Cream portable cabin |
| Microlight office (*traced*) | 14 x 8 | 2.8 | Tan flat-roofed cabins by the apron gate |
| Small east hangar | 22 x 19 | 6.5 | Modern teal shed with white trim (2020 photo). Operator unknown |
| Tiger Helicopters offices | 19 x 16 | 6.5 | Blue walls and roof |
| Tiger Helicopters hangar | 75 x 21 | 7.5 | Long **teal** steel shed with two wide grey doors facing the apron, pale roof with rows of rooflights (2020 photo) |
| Glider hangar (*traced*) | 40 x 26 | 7 | Pale and grey gable roof. Gliding club use is inferred |
| Older shed beside it (*traced*) | 25 x 12 | 4.5 | Dull grey-brown. Use unknown |
| Three farm sheds | 80 x 22 each | 5.5 | Long grey sheds, not part of the airfield |

**Smaller items:**

- Fuel bay at the clubhouse's west end, with grey pumps inside double yellow lines.
- Orange windsock west of the apron.
- Signals square on the grass south of the tower, with nine round concrete hardstands beside it.
- White flashing beacon on the main hangar's west gable.
- Glider trailer park at the east end, about 14 white trailers.
- Stone memorial to WW2 glider and tug pilots, unveiled in 2016.
- Caravan site north of the main hangar.

**Hangar count:** four are modelled as standing. They are the main hangar, the small east hangar, Tiger's hangar and the probable glider hangar. A further 34 x 11 m hangar was approved in November 2023. I could not confirm it was built, so its JSON entry has `"exists": "unconfirmed"`.

**WW2 survivors:** the Nissen-type clubhouse, the main hangar, the runway slab and the perimeter track. I found no blister hangars. The present tower is not a WW2 watch office.

## Procedures

| Traffic | Height above airfield | Runway 26 | Runway 08 |
|---|---|---|---|
| Fixed-wing | 1,000 ft, wide circuit to the south | Left | Right |
| Helicopters | 700 ft, inside the fixed-wing circuit | Left | Right |
| Microlights | 500 ft, tight circuit | Left | Right |
| Gliders and tug | Variable, to the north | Right | Left |

- **Radio:** 118.155, "Shobdon Information", or "Shobdon Radio" when only air-ground is offered.
- **Fixed-wing circuit from 26:** climb straight ahead to Rowe Ditch, turn left, reach 1,000 ft, pass Pembridge on the left, then fly downwind south of Pembridge and Eardisland. Runway 08 is the reverse.
- **Avoid flying over:** Pembridge, Eardisland, Staunton on Arrow, Hinton Manor, Court of Noke, The Leen, Byletts and Nokelane Head.
- **Gliders:** aerotow only, no winch.
- **One runway at a time:** the three strips may not be used simultaneously.
- **Hazards:** sink and turbulence on approach to 26, mountain-wave windshear in northerly winds, and a 4 ft 6 in fence west of the 08 end.

## Aircraft flown at Shobdon

| Operator | Types |
|---|---|
| Herefordshire Aero Club | Cessna 152, Piper PA-28 Archer II |
| Syndicates | Piper PA-28-140 Cherokee, Grumman AA-5B Tiger |
| Swift Light Flight | Ikarus C42B, Thruster T600N, P&M GT450 flexwing |
| Herefordshire Gliding Club | Grob Twin Astir. Eurofox tug (role inferred). Libelle (ownership not stated) |
| Tiger Helicopters | Robinson R22, R44, R66, Bell 206 JetRanger, Bell 505 |
| Gyroplanes | RotorSport UK Calidus (training there in 2022) |
| Historic | Hotspur glider, Miles Master II, Tiger Moth, Lysander, Fairey Battle, Auster |

**Suggested line-up, easiest to hardest (my opinion):** Ikarus C42, Cessna 152, PA-28 Archer, Twin Astir on aerotow, GT450 flexwing, Miles Master II, Robinson R22. The Hotspur would suit a WW2 bonus mission.

## Short history

- **1940:** opened as Pembridge Landing Ground, used by No. 8 Anti-Aircraft Co-operation Unit. ABCT gives an opening date of 10 October 1939.
- **May 1942:** wide runway and new buildings finished; renamed Shobdon.
- **July 1942 to October 1945:** No. 5 Glider Training School trained 1,345 glider pilots and logged 96,925 glider launches.
- **1961:** Herefordshire Aero Club began flying from the site and still runs it.
- **2005, 2006 and 2012:** hosted the King's Cup air race.

## Landmarks

The JSON has 38, with distance and bearing from the airfield. The most useful for navigation:

- **North:** Shobdon village (1 km), St John's church (2.1 km), Shobdon Arches (2.5 km), and the wooded ridge of Shobdon Hill (326 m).
- **South:** Pembridge and its detached timber bell tower (2.8 km), Eardisland (2.9 km), Weobley church (9 km).
- **East:** Kingsland (4.8 km), Croft Ambrey hillfort (7.5 km), Leominster (10 km), Woofferton's 25 shortwave masts (13 km).
- **West:** Wapley Hill (5.5 km), Presteigne (9 km), Kington (11 km), Hergest Ridge (15 km, 425 m).

All landmark heights above ground are estimates.

## Main uncertainties

1. All building heights, and the widths of the grass taxiways.
2. Which building is the gliding club's hangar. The evidence is circumstantial.
3. Whether the hangar approved in 2023 exists.
4. Current paint colours. The latest ground photos I saw are from 2020 and the imagery is from May 2023. The game uses the colours of 2020.
5. The uses of the small east hangar and the low building beside the tower.

Geograph and Historic England blocked some automated page requests, so I used Geograph photos republished by ABCT and the British Listed Buildings copy of the Arches listing.

## Sources

- [UK AIP, EGBS](https://www.aurora.nats.co.uk/htmlAIP/Publications/2026-12-24-AIRAC/html/eAIP/EG-AD-2.EGBS-en-GB.html) and its [aerodrome chart](https://www.aurora.nats.co.uk/htmlAIP/Publications/2026-12-24-AIRAC/graphics/449695.pdf)
- [Pooleys plate, 2025](https://www.pooleys.com/media/12idnqcr/shobdon-egbs_cropped.pdf), [AFE plate, November 2025](https://byp-shobdon.pages.dev/Shobdon.pdf), [CIX VFR Club sheet](https://www.cixvfrclub.org.uk/operations/airfieldData/UK/EGBS_Shobdon.pdf)
- Airfield website: [information](https://www.shobdonairfield.co.uk/airfield-information), [history](https://www.shobdonairfield.co.uk/history), [groups](https://www.shobdonairfield.co.uk/shobdon-groups), [learn to fly](https://www.shobdonairfield.co.uk/learn-to-fly)
- Herefordshire Gliding Club: [visiting pilot notes, 2018](https://shobdongliding.co.uk/pdf/hgcbriefing.pdf) (labelled building plan), [operating procedures, 2026](https://shobdongliding.co.uk/pdf/SOP.pdf), [newsletter, 2021](https://shobdongliding.co.uk/pdf/newsletter.pdf)
- [Swift Light Flight aircraft](https://swiftlightflight.co.uk/our-aircraft/), [Tiger Helicopters fleet](https://www.flightlogger.net/blog/from-shobdon-to-the-skies-tiger-helicopters-goes-digital-with-flightlogger), [AAIB report on G-TGLG](https://assets.publishing.service.gov.uk/media/627a8172e90e0712d8bb639e/Rotorsport_UK_Calidus_G-TGLG_06-22.pdf), [Eurofox G-CIFO](https://airhistory.net/photo/546057/G-CIFO)
- [Wikipedia: Shobdon Airfield](https://en.wikipedia.org/wiki/Shobdon_Airfield), [UK Airfield Guide](https://www.ukairfieldguide.net/airfields/Shobdon), [ABCT](https://abct.org.uk/airfields/airfield-finder/shobdon-pembridge)
- Planning: [P232178, light aircraft hangar](https://www.herefordshire.gov.uk/info/200142/planning_services/planning_application_search/details?id=232178), [news report](https://www.sunshineradio.co.uk/ludlow/news/local-news/new-hangar-approved-for-shobdon-airfield/), [010706, Tiger hangar](https://www.herefordshire.gov.uk/info/200142/planning_services/planning_application_search/details?id=010706)
- [Shobdon Arches listing](https://britishlistedbuildings.co.uk/101082094-shobdon-arches-shobdon), [T2 hangar dimensions](https://www.challoner.com/aviation/hangars/type-t2.html)
- Photos viewed on 27 December 2026 for shapes and colours, not copied: 17 Geograph photos of 2007 to 2020 on [Wikimedia Commons](https://commons.wikimedia.org/w/index.php?search=Shobdon+airfield&ns6=1) (CC BY-SA 2.0), above all nos. 6199512, 6199513, 6707287, 6707559, 6707578 and 5210600
- Photos viewed earlier, not copied: Geograph (Richard Webb, Andy Dolman, Peter Evans, Ian Capper; CC BY-SA 2.0) and Airport-Data.com (Chris Hall; all rights reserved)
- Esri World Imagery (Vantor, 24 May 2023), viewed for measurement and colour only

**Attribution the game needs:** "Contains data © OpenStreetMap contributors, available under the Open Database Licence (ODbL)", with a link to https://www.openstreetmap.org/copyright. The JSON is partly derived from OSM, so ODbL share-alike applies if it is published. Do not ship the plates, photos or aerial images.
