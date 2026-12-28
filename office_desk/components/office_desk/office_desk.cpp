#include "office_desk.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace esphome::office_desk {

using tessera::Font;
using tessera::Tone;
namespace ui = tessera::ui;

static constexpr uint32_t ICON_POWER = 0xF0425, ICON_PLUS = 0xF0415, ICON_MINUS = 0xF0374, ICON_PLAY = 0xF040A,
                          ICON_PAUSE = 0xF03E4, ICON_NEXT = 0xF04AD, ICON_QUIETER = 0xF075E, ICON_LOUDER = 0xF075D,
                          ICON_BELL = 0xF12E6;
static constexpr uint32_t RINGING_SECONDS = 60, RECENT_SECONDS = 3600;

// The four light presets: a white shade and a brightness that Hue's white and colour lamps all reach.
struct Preset { const char *text; int kelvin, percent; };
static constexpr Preset PRESETS[4] = {{"p_focus", 5000, 100}, {"p_call", 4000, 70}, {"p_relax", 2700, 40}, {"p_evening", 2200, 15}};

// A scene of the person's own on a preset key takes the preset's place.
static constexpr const char *SCENES[4] = {"scene_1", "scene_2", "scene_3", "scene_4"};

enum Row : uint8_t { LIGHT, SHADES, MUSIC, FOCUS, HEATING, ROWS };
enum Key : uint8_t { DIM, BRIGHTEN, POWER, SHADE_1, SHADE_2, SHADE_3, SHADE_4, PLAY, NEXT, QUIETER, LOUDER, START, ALL_OFF, COOLER, WARMER, KEYS };

// "2026-12-28T16:49:12.345+00:00", the state of an event entity (always UTC), as seconds since 1970; 0 for anything else.
static uint32_t moment(const char *text) {
  int y, m, d, hh, mm, ss;
  if (sscanf(text, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &m, &d, &hh, &mm, &ss) != 6) return 0;
  y -= m <= 2;  // days_from_civil, Howard Hinnant
  const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t days = era * 146097LL + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  return static_cast<uint32_t>(days * 86400 + hh * 3600 + mm * 60 + ss);
}

static std::string degrees(float value) {
  char out[12];
  snprintf(out, sizeof(out), "%.1f", value);
  return out;
}

class DeskTile : public tessera::Tile {
 public:
  explicit DeskTile(const tessera::Plugin *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    light_ = c.options["light"] | "";
    music_ = c.options["music"] | "";
    timer_ = c.options["timer"] | "";
    heating_ = c.options["heating"] | "";
    start_ = c.options["focus_start"] | "";
    minutes_ = c.options["minutes"] | 50;
    for (int i = 0; i < 4; i++) scenes_[i] = c.options[SCENES[i]] | "";
    focus_light_ = c.options["focus_light"] | true;
    const char *door = c.options["doorbell"] | "";
    const bool has_door = door[0] != 0;

    int height = c.height, top = 0;
    if (has_door) {
      const int line = std::max(ui::line_height(Font::ICON_SMALL), ui::line_height(Font::BODY));
      bell_ = ui::label(c.parent, Font::ICON_SMALL, theme::MUTED);
      ui::set_text(bell_, ui::icon(ICON_BELL));
      const int icon = ui::text_width(ui::icon(ICON_BELL), Font::ICON_SMALL);
      lv_obj_set_pos(bell_, 0, (line - ui::line_height(Font::ICON_SMALL)) / 2);
      door_ = ui::label(c.parent, Font::BODY, theme::MUTED);
      lv_obj_set_pos(door_, icon + ui::mm(1), (line - ui::line_height(Font::BODY)) / 2);
      lv_obj_set_width(door_, c.width - icon - ui::mm(1));
      top = line + ui::mm(1);
      height -= top;
    }

    // The rows that have an entity; where they do not all fit, the presets give way first, then the heating.
    bool shown[ROWS] = {!light_.empty(), !light_.empty(), !music_.empty(), !timer_.empty(), !heating_.empty()};
    key_ = ui::mm(8);
    gap_ = ui::mm(1);
    const auto count = [&]() { return static_cast<int>(std::count(shown, shown + ROWS, true)); };
    for (Row give : {SHADES, HEATING, FOCUS, MUSIC})
      if (count() > 1 && count() * (key_ + gap_) > height + gap_) shown[give] = false;
    const int rows = count();
    if (!rows) {
      hint_ = ui::text(c.parent, Font::BODY, theme::MUTED);
      lv_obj_set_pos(hint_, 0, top);
      lv_obj_set_size(hint_, c.width, height);
      ui::set_text(hint_, plugin_->text("choose"));
      return;
    }
    const int row_height = height / rows;
    key_ = std::min(key_ * 5 / 4, row_height - gap_);

    for (int r = 0; r < ROWS; r++) {
      if (!shown[r]) continue;
      const int y = top + (row_height - key_) / 2;
      if (r == SHADES) {
        const int width = (c.width - 3 * gap_) / 4;
        for (int i = 0; i < 4; i++) word_key(c.parent, static_cast<Key>(SHADE_1 + i), i * (width + gap_), y, width, plugin_->text(PRESETS[i].text));
      } else {
        int right = c.width;
        if (r == LIGHT) {
          for (Key k : {POWER, BRIGHTEN, DIM}) right = icon_key(c.parent, k, right, y);
        } else if (r == MUSIC) {
          for (Key k : {LOUDER, QUIETER, NEXT, PLAY}) right = icon_key(c.parent, k, right, y);
        } else if (r == HEATING) {
          right = icon_key(c.parent, WARMER, right, y);
          target_width_ = ui::text_width("20.5°", Font::BODY_LARGE) + 2 * gap_;
          target_ = ui::label(c.parent, Font::BODY_LARGE, theme::INK);
          lv_obj_set_width(target_, target_width_);
          lv_obj_set_style_text_align(target_, LV_TEXT_ALIGN_CENTER, 0);
          right -= target_width_;
          lv_obj_set_pos(target_, right, y + (key_ - ui::line_height(Font::BODY_LARGE)) / 2);
          right = icon_key(c.parent, COOLER, right, y);
        } else {
          const int edge = 2 * ui::mm(2);
          const int off = ui::text_width(plugin_->text("all_off"), Font::BODY) + edge;
          const int go = std::max(ui::text_width(plugin_->text("start"), Font::BODY), ui::text_width(plugin_->text("stop"), Font::BODY)) + edge;
          right -= off;
          word_key(c.parent, ALL_OFF, right, y, off, plugin_->text("all_off"));
          right -= gap_ + go;
          word_key(c.parent, START, right, y, go, plugin_->text("start"));
          right -= gap_;
        }
        words(c.parent, static_cast<Row>(r), y, right - gap_);
      }
      top += row_height;
    }
  }

  void on_state(JsonObjectConst data) override {
    JsonObjectConst all = data["entities"];
    JsonObjectConst light = all["light"], music = all["music"], timer = all["timer"], heating = all["heating"], door = all["doorbell"];

    light_there_ = there(light);
    light_on_ = same(light["state"], "on");
    brightness_ = light_on_ ? static_cast<int>(std::lround((light["attributes"]["brightness"] | 0.0f) / 2.55f)) : 0;
    kelvin_ = light_on_ ? static_cast<int>(light["attributes"]["color_temp_kelvin"] | 0.0f) : 0;

    for (int i = 0; i < 4; i++) {
      if (scenes_[i].empty() || !keys_[SHADE_1 + i].block) continue;
      const std::string name = all[SCENES[i]]["name"] | "";
      if (!name.empty()) ui::set_text(keys_[SHADE_1 + i].label, short_name(name, light["name"] | ""));
    }

    music_there_ = there(music);
    playing_ = same(music["state"], "playing");
    paused_ = same(music["state"], "paused");
    title_ = music["attributes"]["media_title"] | "";
    artist_ = music["attributes"]["media_artist"] | "";
    volume_ = music["attributes"]["volume_level"] | NAN;

    timer_there_ = there(timer);
    running_ = same(timer["state"], "active");
    timer_paused_ = same(timer["state"], "paused");
    finishes_ = timer["attributes"]["finishes_at"] | 0u;
    remaining_ = timer["attributes"]["remaining"] | "";

    heating_there_ = there(heating);
    wanted_ = heating["attributes"]["temperature"] | NAN;
    measured_ = heating["attributes"]["current_temperature"] | NAN;
    lowest_ = heating["attributes"]["min_temp"] | 5.0f;
    highest_ = heating["attributes"]["max_temp"] | 30.0f;

    const char *rang = door["state"] | "";
    ringing_ = same(door["state"], "on");
    if (ringing_) rang_ = door["updated"] | tessera::epoch();
    else if (const uint32_t at = moment(rang)) rang_ = at;
    paint(tessera::epoch());
  }

  void on_tick(uint32_t epoch) override { paint_clock(epoch); }
  void on_theme() override { paint(tessera::epoch()); }

  // Only the keys that wish count every fast tap; the others are actions, where a second tap is a bounce.
  bool tap_repeats() override {
    const Key k = under_finger();
    return k == COOLER || k == WARMER || ((k == QUIETER || k == LOUDER) && std::isfinite(volume_));
  }

  void on_tap() override {
    const std::string light = roomy::plain(light_), music = roomy::plain(music_), timer = roomy::plain(timer_), heating = roomy::plain(heating_);
    const Key k = under_finger();
    switch (k) {
      case POWER:
        if (light_there_) tessera::wish(light, tessera::Wish::ON_OFF, light_on_ ? "off" : "on");
        break;
      case DIM:
      case BRIGHTEN: {
        if (!light_there_ || (k == DIM && !light_on_)) break;
        JsonDocument d;
        // Never dims to nothing: the power key turns the light off.
        d["brightness_pct"] = std::clamp(brightness_ + (k == DIM ? -15 : 15), 1, 100);
        tessera::action("light.turn_on", light, d);
        break;
      }
      case SHADE_1:
      case SHADE_2:
      case SHADE_3:
      case SHADE_4: shade(k - SHADE_1); break;
      case PLAY:
        if (music_there_) tessera::wish(music, tessera::Wish::PLAYING, playing_ ? "0" : "1");
        break;
      case NEXT:
        if (music_there_) tessera::action("media_player.media_next_track", music);
        break;
      case QUIETER:
      case LOUDER:
        if (!music_there_) break;
        if (std::isfinite(volume_)) {
          const int next = std::clamp(static_cast<int>(std::lround(volume_ * 100)) + (k == LOUDER ? 5 : -5), 0, 100);
          tessera::wish(music, tessera::Wish::VOLUME, std::to_string(next));
        } else {
          tessera::action(k == LOUDER ? "media_player.volume_up" : "media_player.volume_down", music);
        }
        break;
      case START:
        if (!timer_there_) break;
        if (running_ || timer_paused_) tessera::action("timer.cancel", timer);
        else begin();
        break;
      case ALL_OFF:
        if (light_there_ && light_on_) tessera::wish(light, tessera::Wish::ON_OFF, "off");
        if (music_there_ && playing_) tessera::action("media_player.media_pause", music);
        if (running_ || timer_paused_) tessera::action("timer.cancel", timer);
        break;
      case COOLER:
      case WARMER: {
        if (!heating_there_ || !std::isfinite(wanted_)) break;
        char value[12];
        snprintf(value, sizeof(value), "%.1f", std::clamp(wanted_ + (k == WARMER ? 0.5f : -0.5f), lowest_, highest_));
        tessera::wish(heating, tessera::Wish::TEMPERATURE, value);
        break;
      }
      default: break;
    }
  }

 private:
  struct Place { lv_obj_t *block{}, *label{}; int x = 0, y = 0, width = 0; };

  static bool same(JsonVariantConst value, const char *text) { return strcmp(value | "", text) == 0; }
  static bool there(JsonObjectConst entity) {
    const char *state = entity["state"] | "";
    return state[0] && strcmp(state, "unavailable") != 0;
  }

  void key(lv_obj_t *parent, Key id, int x, int y, int width, Font face) {
    Place &p = keys_[id];
    p.x = x, p.y = y, p.width = width;
    p.block = ui::block(parent, theme::BUTTON);
    lv_obj_set_pos(p.block, x, y);
    lv_obj_set_size(p.block, width, key_);
    ui::takes_taps(p.block);
    p.label = ui::label(p.block, face, theme::INK);
    lv_obj_set_width(p.label, width);
    lv_obj_set_style_text_align(p.label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(p.label, 0, (key_ - ui::line_height(face)) / 2);
  }
  // A square key ending at `right`; returns where the next one ends.
  int icon_key(lv_obj_t *parent, Key id, int right, int y) {
    key(parent, id, right - key_, y, key_, ui::line_height(Font::ICON) <= key_ ? Font::ICON : Font::ICON_SMALL);
    static constexpr uint32_t ICONS[KEYS] = {ICON_MINUS, ICON_PLUS, ICON_POWER, 0, 0, 0, 0, ICON_PLAY, ICON_NEXT, ICON_QUIETER, ICON_LOUDER, 0, 0, ICON_MINUS, ICON_PLUS};
    ui::set_text(keys_[id].label, ui::icon(ICONS[id]));
    return right - key_ - gap_;
  }
  void word_key(lv_obj_t *parent, Key id, int x, int y, int width, const char *text) {
    key(parent, id, x, y, width, Font::BODY);
    ui::set_text(keys_[id].label, text);
  }
  // A row's two lines, from the left edge to `width`; one line where the row is too low for two.
  void words(lv_obj_t *parent, Row r, int y, int width) {
    const int first = ui::line_height(Font::BODY_LARGE), second = ui::line_height(Font::BODY);
    const bool two = first + second <= key_ + gap_;
    const int top = y + (key_ - first - (two ? second : 0)) / 2;
    names_[r] = ui::label(parent, Font::BODY_LARGE, theme::INK);
    lv_obj_set_pos(names_[r], 0, top);
    lv_obj_set_width(names_[r], width);
    ui::marquee(names_[r], r == MUSIC);
    if (!two) return;
    states_[r] = ui::label(parent, Font::BODY, theme::MUTED);
    lv_obj_set_pos(states_[r], 0, top + first);
    lv_obj_set_width(states_[r], width);
  }

  Key under_finger() const {
    const tessera::Point p = tessera::tap_point();
    for (int k = 0; k < KEYS; k++) {
      const Place &at = keys_[k];
      if (at.block && p.x >= at.x && p.x < at.x + at.width && p.y >= at.y && p.y < at.y + key_) return static_cast<Key>(k);
    }
    return KEYS;
  }

  // "Office Relax" beside the light "Office" is "Relax": Hue puts the room before each scene.
  static std::string short_name(const std::string &name, const std::string &room) {
    if (!room.empty() && name.size() > room.size() + 1 && name.compare(0, room.size(), room) == 0 && name[room.size()] == ' ')
      return name.substr(room.size() + 1);
    return name;
  }

  void shade(int i) {
    if (!scenes_[i].empty()) {
      tessera::action("scene.turn_on", roomy::plain(scenes_[i]));
      return;
    }
    if (!light_there_) return;
    const Preset &preset = PRESETS[i];
    JsonDocument d;
    d["color_temp_kelvin"] = preset.kelvin;
    d["brightness_pct"] = preset.percent;
    tessera::action("light.turn_on", roomy::plain(light_), d);
  }
  void begin() {
    char duration[12];
    snprintf(duration, sizeof(duration), "%02d:%02d:00", minutes_ / 60, minutes_ % 60);
    JsonDocument d;
    d["duration"] = duration;
    tessera::action("timer.start", roomy::plain(timer_), d);
    if (focus_light_ && !light_.empty()) shade(0);
    const std::string also = roomy::plain(start_);
    if (!also.empty()) tessera::action(also.rfind("scene.", 0) == 0 ? "scene.turn_on" : "script.turn_on", also);
  }

  void say(Row r, const std::string &name, const std::string &state) {
    if (!names_[r]) return;
    // One line only: the state says more than the name.
    ui::set_text(names_[r], states_[r] ? name : state);
    ui::set_color(names_[r], theme::INK);
    if (!states_[r]) return;
    ui::set_text(states_[r], state);
    ui::set_color(states_[r], theme::MUTED);
  }
  void light_key(Key k, bool lit) {
    if (!keys_[k].block) return;
    ui::set_fill(keys_[k].block, Tone::NORMAL, lit ? theme::ACCENT : theme::BUTTON);
    ui::set_color(keys_[k].label, lit ? theme::ON_ACCENT : theme::INK);
  }

  void paint(uint32_t epoch) {
    if (hint_) ui::set_color(hint_, theme::MUTED);
    const char *missing = plugin_->text("missing");
    for (int k = 0; k < KEYS; k++) {
      bool lit = (k == POWER && light_on_) || (k == PLAY && playing_) || (k == START && (running_ || timer_paused_));
      if (k >= SHADE_1 && k <= SHADE_4) {
        const Preset &p = PRESETS[k - SHADE_1];
        lit = scenes_[k - SHADE_1].empty() && light_on_ && std::abs(kelvin_ - p.kelvin) < 150 && std::abs(brightness_ - p.percent) <= 3;
      }
      light_key(static_cast<Key>(k), lit);
    }
    say(LIGHT, plugin_->text("light"), !light_there_ ? missing : !light_on_ ? plugin_->text("off")
        : brightness_ > 0 ? std::to_string(brightness_) + " %" : plugin_->text("on"));
    if (names_[MUSIC]) {
      const std::string title = roomy::plain(title_), artist = roomy::plain(artist_);
      const bool song = music_there_ && (playing_ || paused_) && !title.empty();
      const char *quiet = !music_there_ ? missing : playing_ ? plugin_->text("on") : paused_ ? plugin_->text("paused") : plugin_->text("nothing");
      if (song) say(MUSIC, title, !states_[MUSIC] ? title : artist.empty() ? quiet : artist);
      else say(MUSIC, plugin_->text("music"), quiet);
    }
    if (keys_[PLAY].block) ui::set_text(keys_[PLAY].label, ui::icon(playing_ ? ICON_PAUSE : ICON_PLAY));
    if (keys_[START].block) ui::set_text(keys_[START].label, plugin_->text(running_ || timer_paused_ ? "stop" : "start"));
    say(HEATING, plugin_->text("heating"), !heating_there_ ? missing : std::isfinite(measured_) ? tessera::fill(plugin_->text("now"), "t", degrees(measured_)) : "");
    if (target_) {
      ui::set_text(target_, heating_there_ && std::isfinite(wanted_) ? degrees(wanted_) + "°" : plugin_->text("off"));
      ui::set_color(target_, theme::INK);
    }
    paint_clock(epoch);
  }

  // What the clock alone changes: the countdown and how long ago the doorbell rang.
  void paint_clock(uint32_t epoch) {
    if (names_[FOCUS]) {
      std::string left;
      if (!timer_there_) left = plugin_->text("missing");
      else if (running_ && epoch && finishes_) {
        const uint32_t s = finishes_ > epoch ? finishes_ - epoch : 0;
        char out[16];
        if (s >= 3600) snprintf(out, sizeof(out), "%u:%02u:%02u", static_cast<unsigned>(s / 3600), static_cast<unsigned>(s / 60 % 60), static_cast<unsigned>(s % 60));
        else snprintf(out, sizeof(out), "%02u:%02u", static_cast<unsigned>(s / 60), static_cast<unsigned>(s % 60));
        left = out;
      } else if (timer_paused_) left = remaining_.empty() ? plugin_->text("paused") : roomy::plain(remaining_);
      else left = tessera::format(plugin_->text("minutes"), minutes_);
      say(FOCUS, plugin_->text("focus"), left);
    }
    if (!door_) return;
    const uint32_t ago = epoch > rang_ ? epoch - rang_ : 0;
    const bool now = ringing_ || (rang_ && epoch && ago < RINGING_SECONDS);
    const bool recent = rang_ && epoch && ago < RECENT_SECONDS;
    ui::set_text(door_, now ? std::string(plugin_->text("door_now")) : recent ? tessera::fill(plugin_->text("door_at"), "t", tessera::clock_text(rang_)) : std::string(plugin_->text("door_quiet")));
    const theme::Role role = now || recent ? theme::INK : theme::MUTED;
    ui::set_color(door_, role);
    ui::set_color(bell_, role);
    ui::set_card_color(now ? tessera::CardColor::ORANGE : tessera::CardColor::NONE);
  }

  const tessera::Plugin *plugin_;
  tessera::Text scenes_[4];
  tessera::Text light_, music_, timer_, heating_, start_, title_, artist_, remaining_;
  Place keys_[KEYS];
  lv_obj_t *names_[ROWS]{}, *states_[ROWS]{};
  lv_obj_t *target_{}, *bell_{}, *door_{}, *hint_{};
  int key_ = 0, gap_ = 0, target_width_ = 0, minutes_ = 50, brightness_ = 0, kelvin_ = 0;
  float volume_ = NAN, wanted_ = NAN, measured_ = NAN, lowest_ = 5, highest_ = 30;
  uint32_t finishes_ = 0, rang_ = 0;
  bool focus_light_ = true, light_there_ = false, light_on_ = false, music_there_ = false, playing_ = false, paused_ = false;
  bool timer_there_ = false, running_ = false, timer_paused_ = false, heating_there_ = false, ringing_ = false;
};

void OfficeDesk::setup() {
  add_tile("desk", [this]() { return new DeskTile(this); });
}

}  // namespace esphome::office_desk
