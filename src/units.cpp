// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "units.hpp"

#include "text.hpp"

#include <map>
#include <vector>

namespace lc {

namespace {

mpq_class qz(const mpz_class& z) {
  mpz_class one;
  mpz_set_ui(one.get_mpz_t(), 1);
  mpq_class q(z, one);
  q.canonicalize();
  return q;
}

struct Row {
  const char* name;
  UnitInfo info;
};

const std::vector<Row>& table() {
  static const std::vector<Row> rows = [] {
    std::vector<Row> r;
    auto add = [&](const char* name, const char* symbol, Dimensions dim, const mpq_class& factor,
                   bool customary = false, bool ambiguous = false, int calendar = 0) {
      UnitInfo u;
      u.symbol = symbol;
      u.dim = dim;
      u.factor = factor;
      u.factor.canonicalize();
      u.offset = 0;
      u.customary = customary;
      u.ambiguous_meter = ambiguous;
      u.calendar = calendar;
      u.found = true;
      r.push_back(Row{name, u});
    };
    auto add_temp = [&](const char* name, const char* symbol, const mpq_class& factor,
                        const mpq_class& offset) {
      UnitInfo u;
      u.symbol = symbol;
      u.dim = Dimensions{0, 0, 0, 1, 0};
      u.factor = factor;
      u.factor.canonicalize();
      u.offset = offset;
      u.offset.canonicalize();
      u.temperature = true;
      u.found = true;
      r.push_back(Row{name, u});
    };

    const Dimensions L{1, 0, 0, 0, 0};
    const Dimensions M{0, 1, 0, 0, 0};
    const Dimensions T{0, 0, 1, 0, 0};
    const Dimensions B{0, 0, 0, 0, 1};
    const Dimensions A{2, 0, 0, 0, 0};
    const Dimensions V{3, 0, 0, 0, 0};

    const mpq_class inch = q_make(127, 5000);
    const mpq_class foot = inch * 12;
    const mpq_class yard = foot * 3;
    const mpq_class mile = q_make(201168, 125);
    const mpq_class nmi = q_make(1852, 1);

    add("m", "m", L, 1, false, true);
    add("meter", "m", L, 1);
    add("meters", "m", L, 1);
    add("cm", "cm", L, q_make(1, 100));
    add("mm", "mm", L, q_make(1, 1000));
    add("km", "km", L, 1000);
    add("in", "in", L, inch, true);
    add("inch", "in", L, inch, true);
    add("inches", "in", L, inch, true);
    add("pt", "pt", L, inch / 72);
    add("point", "pt", L, inch / 72);
    add("points", "pt", L, inch / 72);
    add("pc", "pc", L, inch / 6);
    add("pica", "pc", L, inch / 6);
    add("picas", "pc", L, inch / 6);
    {
      UnitInfo u;
      u.symbol = "px";
      u.dim = L;
      u.factor = inch / 96;
      u.factor.canonicalize();
      u.offset = 0;
      u.scale = 1;
      u.found = true;
      r.push_back(Row{"px", u});
      r.push_back(Row{"pixel", u});
      r.push_back(Row{"pixels", u});
      UnitInfo em = u;
      em.symbol = "em";
      em.scale = 2;
      em.factor = (inch / 96) * 16;
      em.factor.canonicalize();
      r.push_back(Row{"em", em});
    }
    add("ft", "ft", L, foot, true);
    add("foot", "ft", L, foot, true);
    add("feet", "ft", L, foot, true);
    add("yd", "yd", L, yard, true);
    add("yard", "yd", L, yard, true);
    add("yards", "yd", L, yard, true);
    add("mi", "mi", L, mile);
    add("mile", "mi", L, mile);
    add("miles", "mi", L, mile);
    add("nmi", "nmi", L, nmi);

    const mpq_class ft2 = foot * foot;
    const mpq_class m2 = 1;
    add("ft2", "ft^2", A, ft2);
    add("m2", "m^2", A, m2);
    add("acre", "acre", A, ft2 * 43560);
    add("ha", "ha", A, 10000);
    add("hectare", "ha", A, 10000);

    const mpq_class in3 = inch * inch * inch;
    const mpq_class gal = in3 * 231;
    const mpq_class litre = q_make(1, 1000);
    add("l", "L", V, litre);
    add("L", "L", V, litre);
    add("liter", "L", V, litre);
    add("litre", "L", V, litre);
    add("liters", "L", V, litre);
    add("ml", "mL", V, litre / 1000);
    add("mL", "mL", V, litre / 1000);
    add("m3", "m^3", V, 1);
    add("gal", "gal", V, gal);
    add("gallon", "gal", V, gal);
    add("gallons", "gal", V, gal);
    add("qt", "qt", V, gal / 4);
    add("quart", "qt", V, gal / 4);
    add("quarts", "qt", V, gal / 4);
    add("pint", "pint", V, gal / 8);
    add("pints", "pint", V, gal / 8);
    add("cup", "cup", V, gal / 16);
    add("cups", "cup", V, gal / 16);
    // A metric cup is 250 mL exactly.
    add("mcup", "mcup", V, q_make(1, 4000));
    add("metriccup", "mcup", V, q_make(1, 4000));
    add("floz", "fl oz", V, gal / 128);
    add("tbsp", "tbsp", V, gal / 256);
    add("tablespoon", "tbsp", V, gal / 256);
    add("tablespoons", "tbsp", V, gal / 256);
    add("tsp", "tsp", V, gal / 768);
    add("teaspoon", "tsp", V, gal / 768);
    add("teaspoons", "tsp", V, gal / 768);

    const mpq_class lb = q_make(45359237, 100000000);
    add("g", "g", M, q_make(1, 1000));
    add("kg", "kg", M, 1);
    add("mg", "mg", M, q_make(1, 1000000));
    add("lb", "lb", M, lb);
    add("lbs", "lb", M, lb);
    add("pound", "lb", M, lb);
    add("pounds", "lb", M, lb);
    add("oz", "oz", M, lb / 16);
    add("tonne", "t", M, 1000);
    add("ton", "ton", M, lb * 2000);

    const mpq_class second = 1;
    const mpq_class minute = 60;
    const mpq_class hour = 3600;
    const mpq_class day = 86400;
    const mpq_class week = day * 7;
    const mpq_class year = q_make(31557600, 1);
    add("s", "s", T, second);
    add("sec", "s", T, second);
    add("second", "s", T, second);
    add("seconds", "s", T, second);
    add("ms", "ms", T, q_make(1, 1000));
    add("us", "us", T, q_make(1, 1000000));
    add("ns", "ns", T, q_make(1, 1000000000));
    add("min", "min", T, minute);
    add("mins", "min", T, minute);
    add("minute", "min", T, minute);
    add("minutes", "min", T, minute);
    add("h", "h", T, hour);
    add("hr", "h", T, hour);
    add("hrs", "h", T, hour);
    add("hour", "h", T, hour);
    add("hours", "h", T, hour);
    add("d", "d", T, day);
    add("day", "d", T, day);
    add("days", "d", T, day);
    add("wk", "wk", T, week);
    add("week", "wk", T, week);
    add("weeks", "wk", T, week);
    add("yr", "yr", T, year, false, false, 1);
    add("year", "yr", T, year, false, false, 1);
    add("years", "yr", T, year, false, false, 1);
    const Dimensions none{};
    add("month", "month", none, 1, false, false, 2);
    add("months", "months", none, 1, false, false, 2);

    const mpq_class mps = 1;
    const mpq_class kmh = q_make(1000, 3600);
    const mpq_class mph = mile / hour;
    const mpq_class knot = nmi / hour;
    add("mph", "mph", Dimensions{1, 0, -1, 0, 0}, mph);
    add("kph", "km/h", Dimensions{1, 0, -1, 0, 0}, kmh);
    add("knot", "knot", Dimensions{1, 0, -1, 0, 0}, knot);
    add("mps", "m/s", Dimensions{1, 0, -1, 0, 0}, mps);
    (void)mps;

    const Dimensions fuel{-2, 0, 0, 0, 0};
    add("mpg", "mpg", fuel, mile / gal);
    add("usmpg", "mpg", fuel, mile / gal);
    // Imperial gallon is exactly 4.54609 litres.
    const mpq_class imp_gal = q_make(454609, 100000000);
    add("ukmpg", "mpg UK", fuel, mile / imp_gal);
    add("mpguk", "mpg UK", fuel, mile / imp_gal);
    add("impmpg", "mpg UK", fuel, mile / imp_gal);
    {
      UnitInfo u;
      u.symbol = "L/100km";
      u.dim = fuel;
      u.factor = q_make(1, 100000000);
      u.factor.canonicalize();
      u.offset = 0;
      u.inverse = true;
      u.found = true;
      r.push_back(Row{"l/100km", u});
      r.push_back(Row{"L/100km", u});
    }

    add("b", "B", B, 1);
    add("B", "B", B, 1);
    add("byte", "B", B, 1);
    add("bytes", "B", B, 1);
    add("bit", "bit", B, q_make(1, 8));
    add("bits", "bit", B, q_make(1, 8));
    add("kb", "kB", B, 1000);
    add("kB", "kB", B, 1000);
    add("mb", "MB", B, qz(z_pow_ui(10, 6)));
    add("MB", "MB", B, qz(z_pow_ui(10, 6)));
    add("gb", "GB", B, qz(z_pow_ui(10, 9)));
    add("GB", "GB", B, qz(z_pow_ui(10, 9)));
    add("tb", "TB", B, qz(z_pow_ui(10, 12)));
    add("TB", "TB", B, qz(z_pow_ui(10, 12)));
    add("kib", "KiB", B, qz(z_pow_ui(2, 10)));
    add("KiB", "KiB", B, qz(z_pow_ui(2, 10)));
    add("mib", "MiB", B, qz(z_pow_ui(2, 20)));
    add("MiB", "MiB", B, qz(z_pow_ui(2, 20)));
    add("gib", "GiB", B, qz(z_pow_ui(2, 30)));
    add("GiB", "GiB", B, qz(z_pow_ui(2, 30)));
    add("tib", "TiB", B, qz(z_pow_ui(2, 40)));
    add("TiB", "TiB", B, qz(z_pow_ui(2, 40)));

    const mpq_class bit = q_make(1, 8);
    add("kbit", "kbit", B, bit * 1000);
    add("mbit", "Mbit", B, bit * qz(z_pow_ui(10, 6)));
    add("gbit", "Gbit", B, bit * qz(z_pow_ui(10, 9)));
    const Dimensions rate{0, 0, -1, 0, 1};
    add("bps", "bit/s", rate, bit);
    add("kbps", "kbit/s", rate, bit * 1000);
    add("mbps", "Mbit/s", rate, bit * qz(z_pow_ui(10, 6)));
    add("gbps", "Gbit/s", rate, bit * qz(z_pow_ui(10, 9)));
    // "Bps" would fold onto "bps" because unit lookup ignores case.
    // Bytes per second are written B/s, kB/s, KiB/s, and so on.
    add("kibs", "KiB/s", rate, qz(z_pow_ui(2, 10)));
    add("mibs", "MiB/s", rate, qz(z_pow_ui(2, 20)));
    add("gibs", "GiB/s", rate, qz(z_pow_ui(2, 30)));

    const mpq_class c_off = q_make(27315, 100);
    const mpq_class f_fac = q_make(5, 9);
    const mpq_class f_off = c_off - q_make(32, 1) * f_fac;
    add_temp("k", "K", 1, 0);
    add_temp("K", "K", 1, 0);
    add_temp("kelvin", "K", 1, 0);
    add_temp("c", "°C", 1, c_off);
    add_temp("C", "°C", 1, c_off);
    add_temp("celsius", "°C", 1, c_off);
    add_temp("degc", "°C", 1, c_off);
    add_temp("°c", "°C", 1, c_off);
    add_temp("f", "°F", f_fac, f_off);
    add_temp("F", "°F", f_fac, f_off);
    add_temp("fahrenheit", "°F", f_fac, f_off);
    add_temp("degf", "°F", f_fac, f_off);
    add_temp("°f", "°F", f_fac, f_off);
    return r;
  }();
  return rows;
}

const std::map<std::string, const UnitInfo*>& index() {
  static const std::map<std::string, const UnitInfo*> map = [] {
    std::map<std::string, const UnitInfo*> m;
    for (const Row& row : table()) {
      m.emplace(lower_ascii(row.name), &row.info);
    }
    return m;
  }();
  return map;
}

}  // namespace

const UnitInfo* lookup_unit(const std::string& name) {
  const auto it = index().find(lower_ascii(name));
  if (it == index().end()) {
    return nullptr;
  }
  return it->second;
}

bool known_unit(const std::string& name) {
  return lookup_unit(name) != nullptr;
}

std::vector<std::string> all_unit_names() {
  std::vector<std::string> names;
  names.reserve(table().size());
  for (const Row& row : table()) {
    names.push_back(row.name);
  }
  return names;
}

namespace {

struct Ingredient {
  const char* name;
  int grams;
};

const Ingredient kIngredients[] = {
    {"flour", 120},
    {"sugar", 200},
    {"brownsugar", 220},
    {"butter", 227},
    {"water", 0},
    {"milk", 245},
    {"rice", 185},
    {"salt", 292},
    {"honey", 340},
    {"oil", 218},
    {"cocoa", 86},
};

std::string ingredient_key(const std::string& name) {
  std::string s = lower_ascii(name);
  if (s == "brown" || s == "brownsugar" || s == "brown_sugar") return "brownsugar";
  if (s == "allpurpose" || s == "all-purpose" || s == "ap") return "flour";
  if (s == "granulated") return "sugar";
  if (s == "vegetableoil" || s == "oliveoil") return "oil";
  if (s == "cocoapowder") return "cocoa";
  return s;
}

const Ingredient* find_ingredient(const std::string& name) {
  const std::string key = ingredient_key(name);
  for (const Ingredient& item : kIngredients) {
    if (key == item.name) return &item;
  }
  return nullptr;
}

mpq_class us_cup_m3() {
  const mpq_class inch = q_make(127, 5000);
  const mpq_class gal = inch * inch * inch * 231;
  mpq_class cup = gal / 16;
  cup.canonicalize();
  return cup;
}

}  // namespace

bool known_ingredient(const std::string& name) {
  return find_ingredient(name) != nullptr;
}

std::string canonical_ingredient(const std::string& name) {
  const Ingredient* item = find_ingredient(name);
  if (!item) return "";
  if (std::string(item->name) == "brownsugar") return "brown sugar";
  return item->name;
}

mpq_class grams_per_us_cup(const std::string& name) {
  const Ingredient* item = find_ingredient(name);
  if (!item) return 0;
  if (item->grams == 0 && std::string(item->name) == "water") {
    // One gram per millilitre. A US cup in m^3, times 1e6, is grams.
    mpq_class grams = us_cup_m3() * 1000000;
    grams.canonicalize();
    return grams;
  }
  return q_make(item->grams, 1);
}

std::vector<std::string> all_ingredient_names() {
  return {"flour", "sugar", "brown sugar", "butter", "water", "milk",
          "rice", "salt", "honey", "oil", "cocoa"};
}

std::string dimension_name(const Dimensions& d, bool affine, bool delta) {
  if (affine || delta || d.K != 0) {
    return "temperature";
  }
  if (d.none()) {
    return "a number";
  }
  if (d.length_only()) {
    return "length";
  }
  if (d.time_only()) {
    return "time";
  }
  if (d.M == 1 && d.L == 0 && d.T == 0 && d.B == 0) {
    return "mass";
  }
  if (d.B == 1 && d.L == 0 && d.M == 0 && d.T == 0) {
    return "data";
  }
  if (d.B == 1 && d.T == -1 && d.L == 0 && d.M == 0) {
    return "a data rate";
  }
  if (d.L == 1 && d.T == -1 && d.M == 0 && d.B == 0) {
    return "speed";
  }
  if (d.L == 3 && d.M == 0 && d.T == 0 && d.B == 0) {
    return "volume";
  }
  if (d.L == 2 && d.M == 0 && d.T == 0 && d.B == 0) {
    return "area";
  }
  if (d.L == 1 && d.T == -2 && d.M == 0 && d.B == 0) {
    return "acceleration";
  }
  if (d.L == -2 && d.M == 0 && d.T == 0 && d.B == 0) {
    return "fuel economy";
  }
  return "a compound unit";
}

}  // namespace lc
