# Night clock

A Tessera screensaver step of its own: a large clock with the date and the outside temperature, shown while the entity
you pick for it is on (an input_boolean, a switch or a binary_sensor). When that entity is off, the next step of the
screensaver's order shows.

Options on the Screensaver card:

- **Clock style**: Flip clock (two flip cards), Large digits (plain digits with a blinking colon), or Segment display
  (classic seven-segment digits like an alarm clock's).
- **Color**: White, or Red, which is softer on the eyes at night.
- **Blinking seconds**: the dot or the colon blinks every second.

Use: in Tessera's Plugins tab, add `https://github.com/richie510/tessera-plugin-night-clock`, then in the Screensaver
card add the Night clock step, choose its entity and drag it first. Needs a Tessera with plugin API 0.29 or later.
