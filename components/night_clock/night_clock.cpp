#include "night_clock.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

namespace esphome::night_clock {

using tessera::Font;
namespace ui = tessera::ui;

// The night clock: the time as large as the glass takes it, with the date under it. Three
// styles (the `style` option) and two colours (`color`):
//
//   flip  - the hours and the minutes on two flip cards, a seconds dot between them (the clock this plugin began as).
//   large - plain digits with a blinking colon, in the largest of Tessera's digit fonts that fits.
//   bold  - classic seven-segment digits, as an alarm clock's: drawn as shapes, so they take any size and no font.
//
// White is Tessera's own dark look; red is a deep red for every part, softer on the eyes at night.
//
// A saver is drawn in the dark look on the black glass whatever the screen's own look. The screen moves the whole of it
// a millimetre every minute (the manifest has no `moves: true`), so it stands still itself. show() makes every part
// once; on_tick() only paints what changed: the colon or dot each second, the digits each minute, the date when the
// day changes. A step of its own gets no outside temperature (only the clock step's faces do), so none is shown.

enum class Style : uint8_t { FLIP, LARGE, BOLD };

// The red: the digits, and the dimmer red of the words under them. A flip card in red is a red so dark it reads as a
// card without giving light.
static const uint32_t RED = 0xD01C12, RED_SOFT = 0x8C1410, RED_CARD = 0x220605;

// The segments of a digit, a to g: the top, the top right, the bottom right, the bottom, the bottom left, the top left,
// the middle. Bit i of a digit's mask is segment i.
static const uint8_t SEGMENTS[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};

class NightSaver : public tessera::Saver {
 public:
  explicit NightSaver(const tessera::Plugin *plugin) : plugin_(plugin) {}

  void show(const tessera::SaverContext &c) override {
    width_ = c.width;
    height_ = c.height;
    parent_ = c.parent;
    // An option the person never touched may not be in the word: read each with its default.
    seconds_ = c.options["seconds"] | true;
    const char *style = c.options["style"] | "flip";
    style_ = std::strcmp(style, "large") == 0 ? Style::LARGE : std::strcmp(style, "bold") == 0 ? Style::BOLD : Style::FLIP;
    const char *color = c.options["color"] | "white";
    red_ = std::strcmp(color, "red") == 0;
    gap_ = ui::mm(4);
    // The words beside and under the clock (AM or PM, the date) in one size, picked from the glass's height: the
    // largest of the screen's text fonts with a line at most 8 % of it (the headline on a Tab5, smaller on a CYD).
    text_font_ = Font::BODY;
    for (Font f : {Font::VALUE, Font::HEADLINE, Font::TITLE, Font::BODY_LARGE}) {
      if (ui::line_height(f) <= height_ * 8 / 100 && ui::covers("Wed, Sep 30 AMP", f)) { text_font_ = f; break; }
    }
    row_h_ = ui::line_height(text_font_);
    // A 12-hour screen writes "12:00 PM": room for AM or PM beside the clock, and the clock centred with it.
    twelve_ = tessera::clock_text(43200).find(' ') != std::string::npos;
    suffix_room_ = twelve_ ? ui::text_width("PM", text_font_) + ui::px(10) : 0;
    switch (style_) {
      case Style::FLIP: show_flip(); break;
      case Style::LARGE: show_large(); break;
      case Style::BOLD: show_bold(); break;
    }
    // AM or PM on a 12-hour screen, at the foot of the minutes, outside them; the date centred under it all.
    suffix_ = ui::label(parent_, text_font_, theme::MUTED);
    soft(suffix_);
    date_ = ui::label(parent_, text_font_, theme::INK_SOFT);
    soft(date_);
  }

  void on_tick(uint32_t epoch) override {
    if (!epoch) {  // the screen's clock is not set yet
      paint_time("--", "--");
      return;
    }
    // The dot or the colon: on in even seconds, off in odd ones. Only its own small boxes are drawn again.
    if (seconds_) blink(epoch % 2 == 0);
    if (epoch / 60 == minute_) return;
    minute_ = epoch / 60;
    // The time as the screen writes it ("14:05", or "2:05 PM" on 12 hours): the hours before the colon, the two
    // digits after it, and what follows them.
    const std::string clock = tessera::clock_text(epoch);
    const size_t colon = clock.find(':');
    if (colon == std::string::npos) return;
    paint_time(clock.substr(0, colon), clock.substr(colon + 1, 2));
    const size_t space = clock.find(' ', colon);
    paint_suffix(space == std::string::npos ? "" : clock.substr(space + 1));
    const tessera::LocalTime now = tessera::local_time(epoch);
    if (now.day != day_) {
      day_ = now.day;
      paint_row();
    }
  }

 private:
  // ---- Colour ----------------------------------------------------------------------------------------------------

  // A label in the main colour, and one of the words under the clock in their softer one (white keeps its role's).
  void ink_label(lv_obj_t *label) { if (red_) lv_obj_set_style_text_color(label, lv_color_hex(RED), 0); }
  void soft(lv_obj_t *label) { if (red_) lv_obj_set_style_text_color(label, lv_color_hex(RED_SOFT), 0); }
  lv_obj_t *fill(lv_obj_t *parent, theme::Role role) {
    lv_obj_t *b = ui::block(parent, role);
    if (red_) lv_obj_set_style_bg_color(b, lv_color_hex(RED), 0);
    return b;
  }

  // The largest of the screen's digit fonts in which `text` fits `w` by `h`; DIGITS when none does.
  static Font largest(const std::string &text, int w, int h) {
    for (Font f : {Font::DIGITS_PAGE, Font::DIGITS_LARGE}) {
      if (ui::covers(text, f) && ui::text_width(text, f) <= w && ui::line_height(f) <= h) return f;
    }
    return Font::DIGITS;
  }

  // Where the digits stand in a line of their font: from the top of a digit to the baseline (Roboto's digits are 0.731
  // of the font's size, its line 1.172 of it), for the colon's dots.
  static void digit_span(Font f, int *top, int *bottom) {
    const lv_font_t *face = ui::font(f);
    const int lh = ui::line_height(f);
    const int base = face ? face->base_line : lh / 5;
    *bottom = lh - base;
    *top = *bottom - lh * 731 / 1172;
  }

  // ---- Flip ------------------------------------------------------------------------------------------------------

  void show_flip() {
    pad_ = ui::mm(3);
    // The cards are as large as the glass takes them, the line under them included: the largest digits that fit.
    const int w = (width_ * 94 / 100 - gap_ - suffix_room_) / 2 - 2 * pad_;
    const int h = (height_ * 92 / 100) - gap_ - row_h_ - 2 * pad_;
    font_ = largest("88", w, h);
    card_w_ = ui::text_width("88", font_) + 2 * pad_;
    card_h_ = ui::line_height(font_) + 2 * pad_;
    top_ = (height_ - card_h_ - gap_ - row_h_) / 2;
    left_ = (width_ - 2 * card_w_ - gap_ - suffix_room_) / 2;
    hours_ = flip_card(left_);
    minutes_ = flip_card(left_ + card_w_ + gap_);
    // The seconds dot, in the middle of the gap between the cards.
    const int dot = ui::mm(2);
    dots_[0] = fill(parent_, theme::INK_SOFT);
    lv_obj_set_style_radius(dots_[0], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_size(dots_[0], dot, dot);
    lv_obj_set_pos(dots_[0], left_ + card_w_ + (gap_ - dot) / 2, top_ + (card_h_ - dot) / 2);
    lv_obj_add_flag(dots_[0], LV_OBJ_FLAG_HIDDEN);
    right_ = left_ + 2 * card_w_ + gap_;
    foot_ = top_ + card_h_;
    row_y_ = top_ + card_h_ + gap_;
  }

  // A flip card: a raised block with the digits in its middle and a hinge across them, the black line where the card
  // folds. The hinge is a child of the digits, so it lies over them.
  lv_obj_t *flip_card(int x) {
    lv_obj_t *card = ui::block(parent_, theme::CARD);
    if (red_) lv_obj_set_style_bg_color(card, lv_color_hex(RED_CARD), 0);
    lv_obj_set_size(card, card_w_, card_h_);
    lv_obj_set_pos(card, x, top_);
    lv_obj_t *digits = ui::label(card, font_, theme::INK);
    ink_label(digits);
    lv_obj_set_width(digits, card_w_);
    lv_obj_set_style_text_align(digits, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(digits, 0, pad_);
    lv_obj_t *hinge = ui::block(digits, theme::CAMERA_PAGE);
    lv_obj_set_style_radius(hinge, 0, 0);
    const int line = ui::px(2) > 1 ? ui::px(2) : 1;
    lv_obj_set_size(hinge, card_w_, line);
    lv_obj_set_pos(hinge, 0, (ui::line_height(font_) - line) / 2);
    return card;
  }

  // ---- Large -----------------------------------------------------------------------------------------------------

  void show_large() {
    // "88:88" in the largest digits that fit, the line under it included; the colon is two dots of our own, so it
    // blinks and needs no glyph (DIGITS has none).
    const int w = width_ * 94 / 100 - suffix_room_;
    const int h = height_ * 92 / 100 - gap_ - row_h_;
    font_ = largest("88:88", w, h);
    const int pair = ui::text_width("88", font_);
    colon_w_ = ui::covers(":", font_) ? ui::text_width(":", font_) : pair / 3;
    const int lh = ui::line_height(font_);
    top_ = (height_ - lh - gap_ - row_h_) / 2;
    left_ = (width_ - 2 * pair - colon_w_ - suffix_room_) / 2;
    hours_ = ui::label(parent_, font_, theme::INK);
    minutes_ = ui::label(parent_, font_, theme::INK);
    for (lv_obj_t *l : {hours_, minutes_}) {
      ink_label(l);
      lv_obj_set_width(l, pair);
    }
    // The hours lean against the colon ("9:05" stays centred on its colon, as a clock's).
    lv_obj_set_style_text_align(hours_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(hours_, left_, top_);
    lv_obj_set_pos(minutes_, left_ + pair + colon_w_, top_);
    int dtop, dbottom;
    digit_span(font_, &dtop, &dbottom);
    const int dot = (dbottom - dtop) / 9 > 2 ? (dbottom - dtop) / 9 : 2;
    colon_dots(left_ + pair + (colon_w_ - dot) / 2, top_ + dtop, dbottom - dtop, dot, true);
    right_ = left_ + 2 * pair + colon_w_;
    foot_ = top_ + dbottom;
    row_y_ = top_ + lh + gap_;
  }

  // ---- Bold ------------------------------------------------------------------------------------------------------

  // A classic seven-segment display: thin bars with pointed ends, the same small gap at every joint, the whole
  // leaning forward a little. Sizes in thousandths of a digit's height: a digit 550 wide, a bar 110 thick, 140
  // between two digits and 210 for the colon's column, the lean 80 over the full height.
  static constexpr int DIGIT_W = 550, BAR_T = 110, BETWEEN = 140, COLON = 210, LEAN = 80;

  void show_bold() {
    // As tall as the glass takes, the line under it and the room for AM or PM beside it included.
    const int units = 4 * DIGIT_W + 2 * BETWEEN + COLON + LEAN;
    const int by_w = (width_ * 94 / 100 - suffix_room_) * 1000 / units;
    const int by_h = height_ * 88 / 100 - gap_ - row_h_;
    seg_h_ = by_w < by_h ? by_w : by_h;
    seg_w_ = seg_h_ * DIGIT_W / 1000;
    seg_t_ = seg_h_ * BAR_T / 1000 > 3 ? seg_h_ * BAR_T / 1000 : 3;
    lean_ = seg_h_ * LEAN / 1000;
    // The colour now, in the saver's dark look: LVGL paints the bars later, outside any call of the saver.
    bar_color_ = red_ ? lv_color_hex(RED) : ui::color(theme::INK);
    const int between = seg_h_ * BETWEEN / 1000, colon = seg_h_ * COLON / 1000;
    const int total = 4 * seg_w_ + 2 * between + colon + lean_;
    left_ = (width_ - total - suffix_room_) / 2;
    top_ = (height_ - seg_h_ - gap_ - row_h_) / 2;
    const int xs[4] = {left_, left_ + seg_w_ + between, left_ + 2 * seg_w_ + between + colon,
                       left_ + 3 * seg_w_ + 2 * between + colon};
    for (int d = 0; d < 4; d++) {
      // One drawing area per digit, as wide as the digit and its lean; it paints its lit bars itself (draw_digit).
      lv_obj_t *area = lv_obj_create(parent_);
      lv_obj_remove_style_all(area);
      lv_obj_remove_flag(area, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_remove_flag(area, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_set_pos(area, xs[d], top_);
      lv_obj_set_size(area, seg_w_ + lean_ + 1, seg_h_);
      lv_obj_add_event_cb(area, draw_digit, LV_EVENT_DRAW_MAIN, this);
      digits_[d] = area;
    }
    // The colon: round dots as thick as a bar, a third and two thirds down, leaning with the digits.
    const int cx = left_ + 2 * seg_w_ + between + (colon - seg_t_) / 2;
    colon_dots(cx, top_, seg_h_, seg_t_, true);
    lv_obj_set_x(dots_[0], cx + lean_ * 7 / 10);  // the upper dot is 0.7 of the height above the foot
    lv_obj_set_x(dots_[1], cx + lean_ * 3 / 10);
    right_ = left_ + total;
    foot_ = top_ + seg_h_;
    row_y_ = top_ + seg_h_ + gap_;
  }

  // Paints a digit's lit bars, each a six-cornered bar with pointed ends, as four triangles.
  static void draw_digit(lv_event_t *e) {
    auto *self = static_cast<NightSaver *>(lv_event_get_user_data(e));
    auto *area = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    int d = 0;
    while (d < 4 && self->digits_[d] != area) d++;
    if (d == 4 || !self->masks_[d]) return;
    lv_area_t box;
    lv_obj_get_coords(area, &box);
    lv_layer_t *layer = lv_event_get_layer(e);
    const float H = self->seg_h_, t = self->seg_t_, h = t / 2, lean = float(self->lean_) / H;
    const float g = t / 5 > 2 ? t / 5 : 2;
    const float L = h, R = self->seg_w_ - h, T = h, M = H / 2, B = H - h;
    // Each bar from one joint to the next, a gap short at each end: level bars along y, upright along x.
    struct Bar { bool level; float from, to, at; };
    const Bar bars[7] = {
        {true, L + g, R - g, T},   // a, the top
        {false, T + g, M - g, R},  // b, the top right
        {false, M + g, B - g, R},  // c, the bottom right
        {true, L + g, R - g, B},   // d, the bottom
        {false, M + g, B - g, L},  // e, the bottom left
        {false, T + g, M - g, L},  // f, the top left
        {true, L + g, R - g, M},   // g, the middle
    };
    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.color = self->bar_color_;
    dsc.opa = LV_OPA_COVER;
    for (int s = 0; s < 7; s++) {
      if (!(self->masks_[d] & (1 << s))) continue;
      const Bar &bar = bars[s];
      float px[6], py[6];
      if (bar.level) {
        const float xs[6] = {bar.from, bar.from + h, bar.to - h, bar.to, bar.to - h, bar.from + h};
        const float ys[6] = {bar.at, bar.at - h, bar.at - h, bar.at, bar.at + h, bar.at + h};
        for (int i = 0; i < 6; i++) { px[i] = xs[i]; py[i] = ys[i]; }
      } else {
        const float xs[6] = {bar.at, bar.at + h, bar.at + h, bar.at, bar.at - h, bar.at - h};
        const float ys[6] = {bar.from, bar.from + h, bar.to - h, bar.to, bar.to - h, bar.from + h};
        for (int i = 0; i < 6; i++) { px[i] = xs[i]; py[i] = ys[i]; }
      }
      // The lean: a point moves right by how far it is above the foot.
      for (int i = 0; i < 6; i++) px[i] += (H - py[i]) * lean;
      // Triangles meet along a line their soft edges both only half cover, which shows as a faint seam. So the bar
      // is laid three times, as fans from three corners: every seam of one fan lies inside a triangle of another,
      // and the bar is solid.
      for (int from : {0, 1, 3}) {
        for (int i = 1; i < 5; i++) {
          const int k[3] = {from, (from + i) % 6, (from + i + 1) % 6};
          for (int j = 0; j < 3; j++) {
            dsc.p[j].x = box.x1 + int(px[k[j]] + 0.5f);
            dsc.p[j].y = box.y1 + int(py[k[j]] + 0.5f);
          }
          lv_draw_triangle(layer, &dsc);
        }
      }
    }
  }

  // Show `n` (0 to 9; -1 blank, 10 a dash) on digit `d`: its area is drawn again only when the digit changed.
  void set_digit(int d, int n) {
    const uint8_t mask = n < 0 ? 0 : n > 9 ? 0x40 : SEGMENTS[n];
    if (mask == masks_[d]) return;
    masks_[d] = mask;
    lv_obj_invalidate(digits_[d]);
  }

  static int digit_of(const std::string &text, size_t i) {
    if (i >= text.size()) return -1;
    const char ch = text[i];
    return ch >= '0' && ch <= '9' ? ch - '0' : ch == '-' ? 10 : -1;
  }

  // ---- Shared ----------------------------------------------------------------------------------------------------

  // The colon: two square dots, a third and two thirds down the digits' height. `round` makes them circles.
  void colon_dots(int x, int y, int h, int dot, bool round) {
    const int ys[2] = {y + h * 3 / 10 - dot / 2, y + h * 7 / 10 - dot / 2};
    for (int i = 0; i < 2; i++) {
      dots_[i] = fill(parent_, theme::INK);
      lv_obj_set_style_radius(dots_[i], round ? LV_RADIUS_CIRCLE : dot / 4, 0);
      lv_obj_set_size(dots_[i], dot, dot);
      lv_obj_set_pos(dots_[i], x, ys[i]);
    }
  }

  void blink(bool on) {
    for (lv_obj_t *dot : dots_) {
      if (!dot || on != lv_obj_has_flag(dot, LV_OBJ_FLAG_HIDDEN)) continue;
      if (on) lv_obj_remove_flag(dot, LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
    }
  }

  void paint_time(const std::string &hours, const std::string &minutes) {
    if (style_ == Style::BOLD) {
      // The hours right-aligned, as an alarm clock's: "9" leaves the first digit dark.
      const size_t n = hours.size();
      set_digit(0, n >= 2 ? digit_of(hours, n - 2) : -1);
      set_digit(1, n >= 1 ? digit_of(hours, n - 1) : -1);
      set_digit(2, digit_of(minutes, 0));
      set_digit(3, digit_of(minutes, 1));
      return;
    }
    // A flip card's digits are its first child; the large style's labels are the digits themselves. DIGITS_PAGE and
    // DIGITS_LARGE have no dash, so the large style shows nothing until the clock is set.
    lv_obj_t *h = style_ == Style::FLIP ? lv_obj_get_child(hours_, 0) : hours_;
    lv_obj_t *m = style_ == Style::FLIP ? lv_obj_get_child(minutes_, 0) : minutes_;
    ui::set_text(h, ui::covers(hours, font_) ? hours : "");
    ui::set_text(m, ui::covers(minutes, font_) ? minutes : "");
  }

  void paint_suffix(const std::string &suffix) {
    // Its baseline on the clock's foot.
    const lv_font_t *face = ui::font(text_font_);
    const int lh = ui::line_height(text_font_), base = face ? face->base_line : lh / 5;
    const int sw = ui::text_width(suffix, text_font_);
    lv_obj_set_width(suffix_, sw > 0 ? sw : 1);
    lv_obj_set_pos(suffix_, right_ + ui::px(8), foot_ - (lh - base));
    ui::set_text(suffix_, suffix);
  }

  // The date as "Sat, Dec 5" (in English; the order and the names are the translation's, part "screen"), or the
  // screen's own date where the plugin has no words for it.
  std::string date_words(uint32_t epoch) const {
    const char *pattern = plugin_ ? plugin_->text("date") : "";
    const char *days = plugin_ ? plugin_->text("days") : "";
    const char *months = plugin_ ? plugin_->text("months") : "";
    if (!*pattern || !*days || !*months) return tessera::date_text(epoch);
    const tessera::LocalTime now = tessera::local_time(epoch);
    std::string text = tessera::fill(pattern, "weekday", word(days, now.weekday - 1));
    text = tessera::fill(text.c_str(), "month", word(months, now.month - 1));
    return tessera::fill(text.c_str(), "day", std::to_string(now.day));
  }

  // The n-th word (from 0) of a list of words split by spaces.
  static std::string word(const char *list, int n) {
    std::string all = list;
    size_t start = 0;
    for (int i = 0; i < n; i++) {
      start = all.find(' ', start);
      if (start == std::string::npos) return "";
      start++;
    }
    const size_t end = all.find(' ', start);
    return all.substr(start, end == std::string::npos ? std::string::npos : end - start);
  }

  // The date, centred under the clock and its AM or PM.
  void paint_row() {
    const uint32_t epoch = tessera::epoch();
    const std::string date = epoch ? date_words(epoch) : "";
    const int dw = ui::text_width(date, text_font_);
    const int x = left_ + (right_ - left_ + suffix_room_ - dw) / 2;
    ui::set_text(date_, date);
    lv_obj_set_width(date_, dw > 0 ? dw : 1);
    lv_obj_set_pos(date_, x, row_y_);
  }

  Style style_ = Style::FLIP;
  Font font_ = Font::DIGITS;
  bool seconds_ = true, red_ = false;
  lv_obj_t *parent_{};
  int width_ = 0, height_ = 0, gap_ = 0, row_h_ = 0, pad_ = 0, card_w_ = 0, card_h_ = 0, colon_w_ = 0;
  int top_ = 0, left_ = 0, right_ = 0, foot_ = 0, row_y_ = 0;
  int seg_w_ = 0, seg_h_ = 0, seg_t_ = 0, lean_ = 0;
  uint32_t minute_ = 0;
  int day_ = 0;
  const tessera::Plugin *plugin_;
  Font text_font_ = Font::BODY;
  bool twelve_ = false;
  int suffix_room_ = 0;
  lv_obj_t *hours_{}, *minutes_{}, *suffix_{}, *date_{};
  lv_obj_t *dots_[2]{};
  lv_obj_t *digits_[4]{};
  uint8_t masks_[4]{};
  lv_color_t bar_color_{};
};

void NightClock::setup() {
  // The id is the saver's id in the manifest, and its step must be the manifest's (own).
  add_saver("night", tessera::SaverStep::OWN, [this]() { return new NightSaver(this); });
}

}  // namespace esphome::night_clock
