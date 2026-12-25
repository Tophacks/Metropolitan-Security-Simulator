// SPDX-License-Identifier: Apache-2.0
#include "World/Identity.h"

#include <iterator>

namespace metro {

std::string makeName(Rng& r) {
    static constexpr const char* first[] = {"Adaeze", "Amir",   "Anneke", "Aria",   "Bao",    "Beatriz", "Callum", "Camille",
                                            "Dario",  "Devika", "Eero",   "Elena",  "Farid",  "Fiona",   "Gareth", "Hana",
                                            "Idris",  "Ines",   "Jonas",  "Kavya",  "Kofi",   "Leila",   "Luca",   "Maren",
                                            "Mateo",  "Mei",    "Nadia",  "Noor",   "Oskar",  "Petra",   "Quinn",  "Rafael",
                                            "Ravi",   "Renata", "Samir",  "Sigrid", "Tamsin", "Tomas",   "Yara",   "Zofia"};
    static constexpr const char* last[] = {
        "Abara",    "Albrecht",  "Arslan",    "Bellamy",  "Castellan",    "Chaudry",  "Darrow", "Desrosiers",
        "Eklund",   "Farrow",    "Galloway",  "Haddad",   "Halvorsen",    "Ibarra",   "Jansen", "Kaminski",
        "Kessler",  "Lachance",  "Lindqvist", "Mbeki",    "Moreau",       "Nakagawa", "Novak",  "Okafor",
        "Oyelaran", "Pelletier", "Quintero",  "Rahimi",   "Rosewood",     "Santoro",  "Sandhu", "Tremaine",
        "Ueda",     "Vance",     "Vasquez",   "Whitlock", "Winterbourne", "Yilmaz",   "Zhang",  "Zielinski"};
    const int f = r.index(static_cast<int>(std::size(first)));
    return std::string(first[f]) + " " + last[r.index(static_cast<int>(std::size(last)))];
}

Identity identityOf(int look) {
    Rng r{static_cast<uint64_t>(static_cast<uint32_t>(look)) * 0x9E3779B97F4A7C15ull + 0x5bd1e995};
    Identity i;
    i.name = makeName(r);
    const double years = r.uniform(), youth = r.uniform(); // the young are more numerous than the old
    i.age = 19 + static_cast<int>(58 * years * (0.55 + 0.45 * youth));
    i.build = r.index(4);
    i.clothes = r.index(12);
    i.pace = 1.4 * r.range(0.86, 1.14) * (i.age > 65 ? 0.85 : 1);
    return i;
}

} // namespace metro
