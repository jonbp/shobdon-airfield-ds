# Changelog

All notable changes to Shobdon Airfield DS are listed here. The format is based on
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project follows
[Semantic Versioning](https://semver.org/spec/v2.0.0.html). For a game, that means:

- **Major:** something players rely on is removed or works differently, such as an aircraft, a mission or the controls
- **Minor:** something new, such as an aircraft, a mission, an airfield or an option
- **Patch:** fixes and tuning

## [Unreleased]

### Added

- Other aircraft at every airfield, not only at Shobdon. They fly circuits, travel from one airfield to another, take off, land, taxi back
  and wait their turn, and go round again if you are on the runway. Airliners use the four airfields with a runway long enough for them. You
  hear their calls on the radio, with where they are going
- Seasons: fresh green in spring, brown and gold in autumn, and snow on fields, trees and roofs in winter. They follow the date in your
  console, or choose one under *Options*. In winter, *Rain* turns into *Snow*
- Stars to collect: the flight plan shows your best result in each mission, for each kind of handling, and a page behind the logbook (X)
  lists them all. They are saved

### Changed

- The aircraft in the circuit at Shobdon has a pilot of its own now, where it used to repeat one recorded flight
- Towns at night: street lamps stand among the houses on the map now, so every village, town and city has its own shape in the dark, and
  Birmingham is lit from one side to the other. They appear one by one as you come closer

### Fixed

- The lights of towns at night no longer come and go in whole groups, flicker, or hang above the horizon as orange blocks

## [1.1.0] - 2026-12-28

### Added

- Saving: the flight plan, options, photographs and best score are still there after you switch the console off. They are kept in
  `ShobdonAirfieldDS.sav`, next to the game on the SD card. In melonDS this needs *Enable DLDI* and an SD card image of at least 1 GB
- A logbook, on X in the flight plan: hours, landings and the best landing in every aircraft, and a passport with a stamp for every
  airfield you have landed at
- The King's Cup, the air race that Shobdon held in 2005, 2006 and 2012: two laps against five others in a handicap race, in any
  aircraft with a propeller. Your best time in every aircraft is saved, and a see-through ghost flies it next to you
- Weapons for every aircraft: twelve kinds, from machine guns, cannon, rockets, missiles, bombs and mines to a laser, plasma, a Tesla coil, a
  freeze ray and a black hole. Choose them in the flight plan, as far as there are places under the wings and the aircraft can carry the
  weight, and change them in the air with Y + A / B or on the touch screen
- Any aircraft can fly the fighting missions, even the glider and the airliners. The raiders fly slower against slow ones
- Airship: a mission against a giant airship with guns and a hangar full of fighters
- Crashes end in an explosion: a fireball, flying pieces and a burning wreck, which falls to the ground if you hit a tower or a roof. The
  glider, which has no fuel, and a bump while taxiing only raise dust. The view moves outside to show it, and the other players see it too
- Engine failures: a mission in which the engine stops and you glide down, and an option for one now and then when you do not expect it
- *Now* as a time of day: the light Shobdon has at this moment, by the clock in your console and the time of year
- Flying together: two to four players over local wireless, in free flight or in a fight
- Fights against a squadron of up to eight CPU pilots, or Blue against Red with CPU pilots on both sides
- Signals between players: ten phrases, flares, coloured smoke, a meeting point on the map and an arrow to a friend
- Left alone for three seconds, the title screen shows one short flight after another under its name: a tour of Shobdon with its tower, hangars, clubhouse, gliding club and wartime runway, aircraft from the Cessna to a jumbo, and four fights. Every scene has its own time of day and weather, never the same twice running
- Back from the flight plan to the title screen with B, or by touching *Title*
- The JBP logo, year and jonbp.co.uk on the title screen
- *Easy* handling: hold L and R together to roll and loop any aircraft with the D-pad
- *Realistic* handling: a trim wheel (hold Y and press L or R), with the trimmed speed on the panel

### Changed

- Shobdon's buildings look like they do in photographs: the pale main hangar with its open doors, the black clubhouse hut with white dormer windows, the teal tower with its balcony and aerials, the teal hangars, the fuel bowser and the fire tender
- *Realistic* handling is rebuilt: the aircraft keeps its trimmed speed with the stick released, each type rolls at a believable rate,
  full rudder gives a sideslip instead of a tumble, and a stall with rudder can turn into a spin
- *Realistic*: the A320 and the Typhoon fly by wire, with limits on angle of attack and g, and on bank in the A320
- The way to the next hoop, runway or raider is marked at the edge of the screen, with the degrees to turn, instead of by a small
  arrow next to its name. In view, airfields get a marker too
- A clearer view: the way to go and the number shot down take up less room at the top of the screen, and the height of the next hoop
  only shows while you are too high or too low
- Bars instead of percentages at the top of the screen, for power and in a fight for health: yours and the Dakota's. Health runs down
  from green through amber to red, where the figure for damage used to go up
- The Chipmunk swings to the right on take-off, as its engine turns the other way; the Pitts pulls less to the side, and the ASK 21's
  nose swings less against its ailerons

### Fixed

- The power button of a DSi (and L+R+START+SELECT) takes you back to the launcher, for example TWiLight Menu++. It used to freeze the
  whole console. The game now finishes saving first, and leaves the others properly when you are flying together
- Clouds keep their shape when you bank in the views from the aircraft. They used to swivel and shrink to a sliver, and smoke tilted with
  the wings
- The aircraft parked on the grass at Shobdon can be seen. They used to be drawn far behind the landscape, so nobody ever did. Do not
  taxi into them
- Smoother flying near airfields, under many clouds and over towns at night: less is worked out for what is out of the picture
- *Realistic*: holding the stick back on the winch, as the tips say, no longer stalls the glider

## [1.0.0] - 2026-12-24

The first release.

### Added

- 164 x 164 km of the Welsh Marches, made from real map and height data and streamed from the card
- 15 aircraft: light aircraft, a glider, classics, airliners and four fighters
- 10 missions: free flight, a first circuit, landing practice, a tour, soaring, sightseeing and four fighting missions
- 28 airfields, with Shobdon (EGBS) laid out from the UK AIP
- Four times of day and eight kinds of weather
- Other aircraft in the circuit, with radio calls
- Working instruments and a moving map on the touch screen
- Three levels of help with handling: Easy, Some help and Realistic

[Unreleased]: https://github.com/jonbp/shobdon-airfield-ds/compare/v1.1.0...HEAD
[1.1.0]: https://github.com/jonbp/shobdon-airfield-ds/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/jonbp/shobdon-airfield-ds/releases/tag/v1.0.0
