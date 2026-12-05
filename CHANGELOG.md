# Changelog

## 0.3.1

- Segment display: solid bars, without the faint seams where the triangles they are drawn from met.
- AM/PM and the date are larger, in one size picked from the screen's height (the headline size on a Tab5), in every
  style. The clock and AM/PM are centred together, the date centred under them.
- The date reads "Sat, Dec 5" in English ("za 5 dec" in Dutch).
- The outside temperature is gone: a step of its own never received it, so it never showed.

## 0.3.0

- The Bold segments style is now Segment display, with classic seven-segment digits: thin bars with pointed ends, the same small gap at every joint,
  a slight forward lean, and round colon dots.

## 0.2.0

- A Clock style option: Flip clock (the old look, now much larger), Large digits, or Bold segments (thick segment digits
  like an alarm clock's, drawn without a font).
- A Color option: White or Red. Red turns the digits, the dots and the words under the clock a deep red.
- The clock takes the largest of Tessera's clock digits that fits the glass (plugin API 0.29).

## 0.1.0

- Flip clock as a step of its own, shown while its entity is on.
