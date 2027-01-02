#include "scenario.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>

namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

// Include chains deeper than this are a cycle or a mistake.
constexpr int kMaxIncludeDepth = 8;

constexpr const char* kBufferViews[] = {"lit", "albedo", "normal", "depth", "roughmetal", "material", "variant"};


// A parse error carrying the field path, e.g. "events[3].key".
struct Error {
    std::string message;
};

[[noreturn]] void fail(const std::string& path, const std::string& what) { throw Error{path + ": " + what}; }

template <std::size_t N, typename Lookup>
std::bitset<N> namesList(const json& list, const std::string& field, Lookup lookup, const std::string& known) {
    if (!list.is_array()) fail(field, "must be a list of names");
    std::bitset<N> out;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string path = field + "[" + std::to_string(i) + "]";
        const std::string name = list[i].is_string() ? list[i].get<std::string>() : std::string();
        if (!list[i].is_string()) fail(path, "must be a string");
        const auto found = lookup(name);
        if (!found) fail(path, "unknown name \"" + name + "\" (" + known + ")");
        out.set(static_cast<std::size_t>(*found));
    }
    return out;
}

std::string screenNames() {
    std::string s;
    for (std::size_t i = 0; i < kScreenCount; ++i) s += std::string(i ? ", " : "") + info(static_cast<Screen>(i)).name;
    return s;
}
std::string featureNames() {
    std::string s;
    for (std::size_t i = 0; i < kFeatureCount; ++i) s += std::string(i ? ", " : "") + info(static_cast<Feature>(i)).name;
    return s;
}

void onlyFields(const json& j, const std::string& path, std::initializer_list<const char*> allowed) {
    if (!j.is_object()) fail(path, "must be an object");
    for (const auto& [key, value] : j.items())
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char* a) { return key == a; }))
            fail(path.empty() ? key : path + "." + key, "unknown field");
}

std::string at(const std::string& path, const char* key) { return path.empty() ? key : path + "." + key; }

bool boolean(const json& j, const std::string& path) {
    if (!j.is_boolean()) fail(path, "must be true or false");
    return j.get<bool>();
}

long integer(const json& j, const std::string& path, long lo, long hi) {
    if (!j.is_number_integer()) fail(path, "must be an integer");
    const long v = j.get<long>();
    if (v < lo || v > hi) fail(path, "must be in " + std::to_string(lo) + "…" + std::to_string(hi));
    return v;
}

double number(const json& j, const std::string& path) {
    if (!j.is_number()) fail(path, "must be a number");
    return j.get<double>();
}

std::string string(const json& j, const std::string& path) {
    if (!j.is_string()) fail(path, "must be a string");
    return j.get<std::string>();
}

WorldPos vec3(const json& j, const std::string& path) {
    if (!j.is_array() || j.size() != 3) fail(path, "must be [x, y, z]");
    return {number(j[0], path + "[0]"), number(j[1], path + "[1]"), number(j[2], path + "[2]")};
}

CellPos cell(const json& j, const std::string& path) {
    if (!j.is_array() || j.size() != 3) fail(path, "must be [x, y, z] (integers)");
    constexpr long kBig = 1L << 40;  // far beyond any test world
    return {integer(j[0], path + "[0]", -kBig, kBig), integer(j[1], path + "[1]", -kBig, kBig),
            integer(j[2], path + "[2]", -kBig, kBig)};
}

std::pair<int, int> size2(const json& j, const std::string& path) {
    if (!j.is_array() || j.size() != 2) fail(path, "must be [width, height]");
    return {static_cast<int>(integer(j[0], path + "[0]", 64, 16384)),
            static_cast<int>(integer(j[1], path + "[1]", 64, 16384))};
}

void parseScene(const json& j, Scenario& s) {
    if (!j.is_array()) fail("scene", "must be a list of operations");
    for (std::size_t i = 0; i < j.size(); ++i) {
        const std::string path = "scene[" + std::to_string(i) + "]";
        const json& op = j[i];
        SceneOp o;
        if (op.is_object() && op.contains("fill")) {
            onlyFields(op, path, {"fill", "from", "to"});
            o.kind = SceneOp::Kind::Fill;
            o.type = string(op["fill"], path + ".fill");
            if (!op.contains("from") || !op.contains("to")) fail(path, "a fill needs \"from\" and \"to\"");
            o.from = cell(op["from"], path + ".from");
            o.to = cell(op["to"], path + ".to");
        } else if (op.is_object() && op.contains("place")) {
            onlyFields(op, path, {"place", "at", "rotation"});
            o.kind = SceneOp::Kind::Place;
            o.type = string(op["place"], path + ".place");
            if (!op.contains("at")) fail(path, "a place needs \"at\"");
            o.from = o.to = cell(op["at"], path + ".at");
            if (op.contains("rotation"))
                o.rotation = static_cast<orient::Rot>(integer(op["rotation"], path + ".rotation", 0, 23));
        } else {
            fail(path, "an operation is {\"fill\": type, \"from\", \"to\"} or {\"place\": type, \"at\", \"rotation\"}");
        }
        s.scene.push_back(std::move(o));
    }
}

void parseEvents(const json& j, Scenario& s) {
    if (!j.is_array()) fail("events", "must be a list");
    s.events.clear();
    s.turns.clear();
    s.cameraMoves.clear();
    for (std::size_t i = 0; i < j.size(); ++i) {
        const std::string path = "events[" + std::to_string(i) + "]";
        const json& e = j[i];
        if (!e.is_object() || !e.contains("frame")) fail(path, "an event is an object with a \"frame\"");
        const long frame = integer(e["frame"], path + ".frame", 0, 1L << 30);
        const bool shift = e.contains("shift") && boolean(e["shift"], path + ".shift");
        auto keyCode = [&](const char* field) {
            const std::string name = string(e[field], at(path, field));
            const auto code = keyFromName(name);
            if (!code) fail(at(path, field), "unknown key \"" + name + "\" (a–z, 0–9, F1–F12)");
            return *code;
        };
        if (e.contains("key")) {
            onlyFields(e, path, {"frame", "key", "shift"});
            const int code = keyCode("key");
            s.events.push_back({frame, {Device::Key, code, true, shift}});
            s.events.push_back({frame + 1, {Device::Key, code, false, shift}});
        } else if (e.contains("hold")) {
            onlyFields(e, path, {"frame", "hold", "until", "shift"});
            const int code = keyCode("hold");
            if (!e.contains("until")) fail(path, "a hold needs \"until\" (the release frame)");
            const long until = integer(e["until"], path + ".until", frame + 1, 1L << 30);
            s.events.push_back({frame, {Device::Key, code, true, shift}});
            s.events.push_back({until, {Device::Key, code, false, shift}});
        } else if (e.contains("click")) {
            onlyFields(e, path, {"frame", "click", "shift"});
            const std::string b = string(e["click"], path + ".click");
            const int code = b == "left" ? GLFW_MOUSE_BUTTON_LEFT
                             : b == "right" ? GLFW_MOUSE_BUTTON_RIGHT
                             : b == "middle" ? GLFW_MOUSE_BUTTON_MIDDLE
                                             : -1;
            if (code < 0) fail(path + ".click", "unknown button \"" + b + "\" (left | right | middle)");
            s.events.push_back({frame, {Device::MouseButton, code, true, shift}});
            s.events.push_back({frame + 1, {Device::MouseButton, code, false, shift}});
        } else if (e.contains("turn")) {
            onlyFields(e, path, {"frame", "turn", "until"});
            if (!e["turn"].is_number()) fail(path + ".turn", "must be degrees a frame");
            if (!e.contains("until")) fail(path, "a turn needs \"until\" (its last frame + 1)");
            s.turns.push_back({frame, integer(e["until"], path + ".until", frame + 1, 1L << 30), e["turn"].get<double>()});
        } else if (e.contains("camera")) {
            onlyFields(e, path, {"frame", "camera"});
            const json& c = e["camera"];
            if (!c.is_object() || !c.contains("pos") || !c.contains("look")) fail(path + ".camera", "needs \"pos\" and \"look\"");
            onlyFields(c, path + ".camera", {"pos", "look"});
            s.cameraMoves.push_back({frame, vec3(c["pos"], path + ".camera.pos"), vec3(c["look"], path + ".camera.look")});
        } else if (e.contains("wheel")) {
            onlyFields(e, path, {"frame", "wheel", "shift"});
            const std::string d = string(e["wheel"], path + ".wheel");
            if (d != "up" && d != "down") fail(path + ".wheel", "must be \"up\" or \"down\"");
            s.events.push_back({frame, {Device::Wheel, d == "up" ? +1 : -1, true, shift}});
        } else {
            fail(path, "an event has one of \"key\", \"hold\", \"click\", \"wheel\", \"turn\", \"camera\"");
        }
    }
    std::stable_sort(s.events.begin(), s.events.end(),
                     [](const ScenarioEvent& a, const ScenarioEvent& b) { return a.frame < b.frame; });
}

void parseChecks(const json& j, Scenario& s) {
    onlyFields(j, "checks", {"absorbance"});
    s.absorbance.clear();
    if (!j.contains("absorbance")) return;
    const json& list = j["absorbance"];
    if (!list.is_array()) fail("checks.absorbance", "must be a list");
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string path = "checks.absorbance[" + std::to_string(i) + "]";
        const json& c = list[i];
        onlyFields(c, path, {"name", "eye", "look", "cubes"});
        AbsorbanceCase k;
        k.name = c.contains("name") ? string(c["name"], path + ".name") : "case " + std::to_string(i);
        if (!c.contains("eye") || !c.contains("look") || !c.contains("cubes")) fail(path, "needs eye, look and cubes");
        k.eye = vec3(c["eye"], path + ".eye");
        k.look = vec3(c["look"], path + ".look");
        if (!c["cubes"].is_array()) fail(path + ".cubes", "must be a list");
        for (std::size_t q = 0; q < c["cubes"].size(); ++q) {
            const std::string cp = path + ".cubes[" + std::to_string(q) + "]";
            const json& cube = c["cubes"][q];
            onlyFields(cube, cp, {"at", "type"});
            if (!cube.contains("at") || !cube.contains("type")) fail(cp, "needs at and type");
            k.cubes.emplace_back(cell(cube["at"], cp + ".at"), string(cube["type"], cp + ".type"));
        }
        s.absorbance.push_back(std::move(k));
    }
}

void parseInto(const json& j, Scenario& s, const std::string& directory, int depth) {
    onlyFields(j, "", {"include", "world", "terrain", "scene", "camera", "window", "view", "render", "tools", "events",
                       "frames", "checks"});
    if (j.contains("include")) {
        if (depth >= kMaxIncludeDepth) fail("include", "includes nest too deeply (a cycle?)");
        const fs::path p = fs::path(directory) / string(j["include"], "include");
        std::ifstream in(p);
        if (!in) fail("include", "cannot read " + p.string());
        std::stringstream text;
        text << in.rdbuf();
        const json inc = json::parse(text.str(), nullptr, false);
        if (inc.is_discarded()) fail("include", p.string() + " is not valid JSON");
        try {
            parseInto(inc, s, p.parent_path().string(), depth + 1);
        } catch (const Error& e) {
            throw Error{p.filename().string() + ": " + e.message};
        }
    }
    if (j.contains("terrain")) {
        onlyFields(j["terrain"], "terrain", {"rungRadius", "handover", "reach3D", "farPixels", "fineReach", "splitLead", "levelKFar", "sweepRays", "blockSpacingMax", "gains", "caveAbundance", "layers", "taper", "scree", "stoneLine", "erosion", "mountains", "terraces"});
        if (j["terrain"].contains("terraces")) {
            const auto& m = j["terrain"]["terraces"];
            if (!m.is_object()) fail("terrain.terraces", "must be an object of terrace tunings");
            onlyFields(m, "terrain.terraces", {"k", "riser", "atF", "spreadF", "atR", "spreadR", "decay", "top", "windingF", "windingR", "blend"});
            auto number = [&](const char* name, double lo, bool open, double hi) -> std::optional<double> {
                if (!m.contains(name)) return std::nullopt;
                const auto& v = m[name];
                const bool ok = v.is_number() && (open ? v.get<double>() > lo : v.get<double>() >= lo) && v.get<double>() <= hi;
                if (!ok)
                    fail(std::string("terrain.terraces.") + name,
                         std::string("must be a number in ") + (open ? "(" : "[") + std::to_string(lo) + ", " + std::to_string(hi) + "]");
                return v.get<double>();
            };
            s.terraceK = number("k", 0.0, false, 4.0);
            s.terraceRiser = number("riser", 0.0, true, 1.0);
            s.terraceAtF = number("atF", -8.0, false, 8.0);
            s.terraceSpreadF = number("spreadF", 0.0, true, 8.0);
            s.terraceAtR = number("atR", -1.0, false, 2.0);
            s.terraceSpreadR = number("spreadR", 0.0, true, 2.0);
            s.terraceDecay = number("decay", 0.0, false, 0.999);
            s.terraceTop = number("top", 4.0, false, 262144.0);
            s.terraceBlend = number("blend", 0.0, true, 1.0);
            // windingF, windingR: lists of 3 and 2 integers in [0, 3].
            const auto windings = [&](const char* name, std::size_t count, int* out) -> bool {
                if (!m.contains(name)) return false;
                const auto& v = m[name];
                const std::string at = std::string("terrain.terraces.") + name;
                if (!v.is_array() || v.size() != count) fail(at, "must be a list of " + std::to_string(count) + " integers in [0, 3]");
                for (std::size_t i = 0; i < count; ++i) {
                    if (!v[i].is_number_integer() || v[i].get<int>() < 0 || v[i].get<int>() > 3) fail(at, "must be a list of " + std::to_string(count) + " integers in [0, 3]");
                    out[i] = v[i].get<int>();
                }
                return true;
            };
            if (std::array<int, 3> w{}; windings("windingF", 3, w.data())) s.terraceWindingF = w;
            if (std::array<int, 2> w{}; windings("windingR", 2, w.data())) s.terraceWindingR = w;
        }
        if (j["terrain"].contains("mountains")) {
            const auto& m = j["terrain"]["mountains"];
            if (!m.is_object()) fail("terrain.mountains", "must be an object of mountain tunings");
            onlyFields(m, "terrain.mountains",
                       {"height", "talus", "strength", "triggerHeight", "triggerLevel", "continentGain", "continentLevel", "lift"});
            // name, lowest, whether the lowest is excluded, highest.
            auto number = [&](const char* name, double lo, bool open, double hi) -> std::optional<double> {
                if (!m.contains(name)) return std::nullopt;
                const auto& v = m[name];
                const bool ok = v.is_number() && (open ? v.get<double>() > lo : v.get<double>() >= lo) && v.get<double>() <= hi;
                if (!ok)
                    fail(std::string("terrain.mountains.") + name,
                         std::string("must be a number in ") + (open ? "(" : "[") + std::to_string(lo) + ", " + std::to_string(hi) + "]");
                return v.get<double>();
            };
            s.mountainHeight = number("height", 0.0, false, 20000.0);
            s.mountainTalus = number("talus", 0.0, false, 5000.0);
            s.mountainStrength = number("strength", 0.0, false, 1.0);
            s.mountainTriggerHeight = number("triggerHeight", 0.0, false, 20000.0);
            s.mountainTriggerLevel = number("triggerLevel", -1.0, false, 1.0);
            s.mountainContinentGain = number("continentGain", 0.0, false, 20.0);
            s.mountainContinentLevel = number("continentLevel", -20000.0, false, 20000.0);
            if (m.contains("lift")) {
                const auto& v = m["lift"];
                if (!v.is_number_integer() || v.get<int>() < 0 || v.get<int>() > 9) fail("terrain.mountains.lift", "must be an integer in [0, 9]");
                s.mountainLift = v.get<int>();
            }
        }
        if (j["terrain"].contains("erosion")) {
            const auto& e = j["terrain"]["erosion"];
            if (!e.is_object()) fail("terrain.erosion", "must be an object of decay, at, spread and contrast");
            onlyFields(e, "terrain.erosion", {"decay", "at", "spread", "contrast"});
            auto number = [&](const char* name, double lo, bool open, double hi) -> std::optional<double> {
                if (!e.contains(name)) return std::nullopt;
                const auto& v = e[name];
                const bool ok = v.is_number() && (open ? v.get<double>() > lo : v.get<double>() >= lo) && v.get<double>() <= hi;
                if (!ok)
                    fail(std::string("terrain.erosion.") + name,
                         std::string("must be a number in ") + (open ? "(" : "[") + std::to_string(lo) + ", " + std::to_string(hi) + "]");
                return v.get<double>();
            };
            s.erosionDecay = number("decay", 0.0, false, 0.999);
            s.erosionAt = number("at", -8.0, false, 8.0);
            s.erosionSpread = number("spread", 0.0, true, 8.0);
            // contrast: {"<wavelength>": d}, a landmass octave's (262,144
            // down to 4, powers of two), d in [0, 1); each optional.
            if (e.contains("contrast")) {
                const auto& c = e["contrast"];
                if (!c.is_object()) fail("terrain.erosion.contrast", "must be an object of landmass wavelengths (\"262144\" down to \"4\") to contrasts");
                for (const auto& [key, v] : c.items()) {
                    const std::string at = "terrain.erosion.contrast." + key;
                    std::size_t index = 0;
                    bool found = false;
                    for (std::uint64_t w = 262144; w >= 4; w /= 2, ++index)
                        if (key == std::to_string(w)) {
                            found = true;
                            break;
                        }
                    if (!found) fail(at, "is not a landmass wavelength (a power of two from 4 to 262144)");
                    if (!v.is_number() || v.get<double>() < 0.0 || v.get<double>() >= 1.0) fail(at, "must be a number in [0, 1)");
                    s.erosionContrast[index] = v.get<double>();
                }
            }
        }
        if (j["terrain"].contains("gains")) {
            const auto& g = j["terrain"]["gains"];
            if (!g.is_object()) fail("terrain.gains", "must be an object of tier gains");
            onlyFields(g, "terrain.gains", {"near", "far"});
            const char* const names[2] = {"near", "far"};  // Tier's order
            for (std::size_t t = 0; t < 2; ++t) {
                if (!g.contains(names[t])) continue;
                const auto& v = g[names[t]];
                if (!v.is_number() || !(v.get<double>() > 0.0 && v.get<double>() <= 1.0))
                    fail(std::string("terrain.gains.") + names[t], "must be a number in (0, 1]");
                s.gains[t] = v.get<double>();
            }
        }
        if (j["terrain"].contains("caveAbundance")) {
            const auto& f = j["terrain"]["caveAbundance"];
            if (!f.is_number() || f.get<double>() < -1.0 || f.get<double>() > 1.0) fail("terrain.caveAbundance", "must be a number in [-1, 1]");
            s.caveAbundance = f.get<double>();
        }
        if (j["terrain"].contains("layers")) {
            const auto& o = j["terrain"]["layers"];
            if (!o.is_object()) fail("terrain.layers", "must be an object of \"soil\", \"subsoil\", \"gravel\"");
            static constexpr const char* kNames[] = {"soil", "subsoil", "gravel"};
            onlyFields(o, "terrain.layers", {"soil", "subsoil", "gravel"});
            for (std::size_t l = 0; l < 3; ++l) {
                if (!o.contains(kNames[l])) continue;
                const auto& f = o[kNames[l]];
                const std::string key = std::string("terrain.layers.") + kNames[l];
                if (!f.is_array() || f.size() != 3 || !f[0].is_number() || !f[1].is_number() || !f[2].is_number() ||
                    f[0].get<double>() < 0.0 || f[0].get<double>() > 16.0 || f[1].get<double>() < 0.0 ||
                    f[1].get<double>() >= f[2].get<double>() || f[2].get<double>() > 90.0)
                    fail(key, "must be [thickness, start, end]: thickness in [0, 16] units, 0 ≤ start < end ≤ 90 degrees");
                s.layers[l] = std::array<double, 3>{f[0].get<double>(), f[1].get<double>(), f[2].get<double>()};
            }
        }
        if (j["terrain"].contains("taper")) {
            const auto& f = j["terrain"]["taper"];
            if (!f.is_number() || f.get<double>() <= 1.0 || f.get<double>() > 16.0) fail("terrain.taper", "must be a number in (1, 16]");
            s.taper = f.get<double>();
        }
        if (j["terrain"].contains("scree")) {
            const auto& f = j["terrain"]["scree"];
            if (!f.is_number() || f.get<double>() < 0.0 || f.get<double>() > 16.0) fail("terrain.scree", "must be a number in [0, 16]");
            s.scree = f.get<double>();
        }
        if (j["terrain"].contains("stoneLine")) {
            const auto& f = j["terrain"]["stoneLine"];
            if (!f.is_array() || f.size() != 3 || !f[0].is_number() || !f[1].is_number() || !f[2].is_number() ||
                f[1].get<double>() < 0.0 || f[2].get<double>() <= 0.0)
                fail("terrain.stoneLine", "must be [height, noise, blend] units, noise ≥ 0, blend > 0");
            s.stoneLine = std::array<double, 3>{f[0].get<double>(), f[1].get<double>(), f[2].get<double>()};
        }
        if (j["terrain"].contains("blockSpacingMax")) {
            const auto& b = j["terrain"]["blockSpacingMax"];
            if (!b.is_number_integer() || (b.get<std::int64_t>() != 4 && b.get<std::int64_t>() != 8))
                fail("terrain.blockSpacingMax", "must be 4 or 8");
            s.blockSpacingMax = b.get<std::int64_t>();
        }
        if (j["terrain"].contains("farPixels")) {
            const auto& f = j["terrain"]["farPixels"];
            if (!f.is_number() || f.get<double>() <= 0.0) fail("terrain.farPixels", "must be a positive number");
            s.farPixels = f.get<double>();
        }
        if (j["terrain"].contains("levelKFar")) {
            const auto& f = j["terrain"]["levelKFar"];
            if (!f.is_number() || f.get<double>() < 8.0 || f.get<double>() > 1024.0) fail("terrain.levelKFar", "must be a number from 8 to 1024");
            s.levelKFar = f.get<double>();
        }
        if (j["terrain"].contains("sweepRays")) {
            const auto& f = j["terrain"]["sweepRays"];
            if (!f.is_number_integer() || f.get<int>() < 0 || f.get<int>() > 256) fail("terrain.sweepRays", "must be an integer from 0 to 256");
            s.sweepRays = f.get<int>();
        }
        if (j["terrain"].contains("splitLead")) {
            const auto& f = j["terrain"]["splitLead"];
            if (!f.is_number() || f.get<double>() < 0.0 || f.get<double>() > 0.5) fail("terrain.splitLead", "must be a number from 0 to 0.5");
            s.splitLead = f.get<double>();
        }
        if (j["terrain"].contains("fineReach")) {
            const auto& f = j["terrain"]["fineReach"];
            if (!f.is_number() || f.get<double>() < 1.0 || f.get<double>() > 2.0) fail("terrain.fineReach", "must be a number from 1 to 2");
            s.fineReach = f.get<double>();
        }
        for (const char* key : {"rungRadius", "handover", "reach3D"}) {
            if (!j["terrain"].contains(key)) continue;
            const auto& f = j["terrain"][key];
            if (!f.is_number() || f.get<double>() <= 0.0) fail(std::string("terrain.") + key, "must be a positive number");
            (std::string(key) == "rungRadius" ? s.rungRadius : std::string(key) == "handover" ? s.handover : s.reach3D) = f.get<double>();
        }
    }
    if (j.contains("world")) {
        onlyFields(j["world"], "world", {"generator", "seed", "randomSeed"});
        if (j["world"].contains("generator")) {
            s.generator = string(j["world"]["generator"], "world.generator");
            if (s.generator != "empty" && s.generator != "terra") fail("world.generator", "must be \"empty\" or \"terra\"");
        }
        if (j["world"].contains("seed")) {
            s.seed = string(j["world"]["seed"], "world.seed");
            for (char c : s.seed)
                if (static_cast<unsigned char>(c) >= 0x80) fail("world.seed", "must be ASCII (normalisation is undecided)");
        }
        if (j["world"].contains("randomSeed")) {
            if (!j["world"]["randomSeed"].is_boolean()) fail("world.randomSeed", "must be true or false");
            s.randomSeed = j["world"]["randomSeed"].get<bool>();
        }
    }
    if (j.contains("scene")) parseScene(j["scene"], s);
    if (j.contains("camera")) {
        const json& c = j["camera"];
        onlyFields(c, "camera", {"pos", "look"});
        if (c.contains("pos")) {
            s.camera = vec3(c["pos"], "camera.pos");
            s.cameraPosSet = true;
        }
        if (c.contains("look")) s.look = vec3(c["look"], "camera.look");
    }
    if (j.contains("window")) {
        const json& w = j["window"];
        onlyFields(w, "window", {"size", "fullscreen", "resize"});
        if (w.contains("size")) std::tie(s.width, s.height) = size2(w["size"], "window.size");
        if (w.contains("fullscreen")) {
            const json& f = w["fullscreen"];
            if (f.is_boolean()) {
                s.fullscreen = f.get<bool>();
                s.fullscreenWidth = s.fullscreenHeight = 0;
            } else {
                std::tie(s.fullscreenWidth, s.fullscreenHeight) = size2(f, "window.fullscreen");
                s.fullscreen = true;
            }
        }
        if (w.contains("resize")) {
            onlyFields(w["resize"], "window.resize", {"frame", "size"});
            if (!w["resize"].contains("frame") || !w["resize"].contains("size"))
                fail("window.resize", "needs frame and size");
            s.resizeFrame = integer(w["resize"]["frame"], "window.resize.frame", 0, 1L << 30);
            std::tie(s.resizeWidth, s.resizeHeight) = size2(w["resize"]["size"], "window.resize.size");
        }
    }
    if (j.contains("view")) {
        const json& v = j["view"];
        onlyFields(v, "view", {"buffer", "screens", "features", "tabs", "preview"});
        if (v.contains("buffer")) {
            const std::string name = string(v["buffer"], "view.buffer");
            const auto it = std::find_if(std::begin(kBufferViews), std::end(kBufferViews),
                                         [&](const char* b) { return name == b; });
            if (it == std::end(kBufferViews))
                fail("view.buffer", "unknown view \"" + name + "\" (lit, albedo, normal, depth, roughmetal, material, variant)");
            s.bufferView = static_cast<int>(it - std::begin(kBufferViews)) + 1;
        }
        if (v.contains("screens"))
            s.screens = namesList<kScreenCount>(v["screens"], "view.screens", screenNamed, screenNames());
        if (v.contains("features"))
            s.features = namesList<kFeatureCount>(v["features"], "view.features", featureNamed, featureNames());
        if (v.contains("preview")) s.preview = boolean(v["preview"], "view.preview");
        // A screen's tab to show: {"stats": "GPU
        // performance"}; the screen must be open.
        if (v.contains("tabs")) {
            const json& t = v["tabs"];
            if (!t.is_object()) fail("view.tabs", "an object of screen to tab, e.g. {\"stats\": \"render\"}");
            for (const auto& [screenName, tab] : t.items()) {
                const std::string field = "view.tabs." + screenName;
                const std::optional<Screen> screen = screenNamed(screenName);
                if (!screen) fail(field, "unknown screen (" + screenNames() + ")");
                const std::span<const char* const> tabs = tabsOf(*screen);
                std::string known;
                for (const char* n : tabs) known += std::string(known.empty() ? "" : ", ") + n;
                if (tabs.empty()) fail(field, "the screen has no tabs");
                const std::string name = string(tab, field);
                const std::optional<std::size_t> k = tabNamed(*screen, name);
                if (!k) fail(field, "unknown tab \"" + name + "\" (" + known + ")");
                if (!s.screens.test(static_cast<std::size_t>(*screen))) fail(field, "the screen isn't in view.screens");
                s.tabs[static_cast<std::size_t>(*screen)] = k;
            }
        }
    }
    if (j.contains("render")) {
        const json& r = j["render"];
        onlyFields(r, "render", {"anisotropy", "variants", "cull", "glassFrames", "momentBias", "faceOrder", "oitView",
                                 "mesher", "moveEvery", "soak", "poolMemory", "haze", "slopeNormals", "sun"});
        if (r.contains("slopeNormals")) {
            const json& v = r["slopeNormals"];
            if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number() || v[0].get<double>() < 0.0 ||
                v[1].get<double>() < v[0].get<double>())
                fail("render.slopeNormals", "must be [start, end] distances, 0 ≤ start ≤ end");
            s.slopeNormals = std::array<float, 2>{v[0].get<float>(), v[1].get<float>()};
        }
        if (r.contains("haze")) {
            const json& h = r["haze"];
            onlyFields(h, "render.haze", {"full", "scale", "tint", "blur"});
            HazeSettings z;
            auto positive = [&](const char* key, float& v) {
                if (!h.contains(key)) return;
                v = static_cast<float>(number(h[key], std::string("render.haze.") + key));
                if (!(v > 0.0f)) fail(std::string("render.haze.") + key, "must be positive");
            };
            auto unit = [&](const char* key, float& v) {
                if (!h.contains(key)) return;
                v = static_cast<float>(number(h[key], std::string("render.haze.") + key));
                if (!(v >= 0.0f && v <= 1.0f)) fail(std::string("render.haze.") + key, "must be within [0, 1]");
            };
            positive("full", z.full);
            positive("scale", z.scale);
            unit("tint", z.tint);
            unit("blur", z.blur);
            s.haze = z;
        }
        if (r.contains("sun")) {
            const json& u = r["sun"];
            onlyFields(u, "render.sun", {"mode", "cycleMinutes", "latitude", "low"});
            SunSettings z = s.sun.value_or(SunSettings{});
            if (u.contains("mode")) {
                if (!u["mode"].is_string() || (u["mode"] != "fixed" && u["mode"] != "moving"))
                    fail("render.sun.mode", "must be \"fixed\" or \"moving\"");
                z.mode = u["mode"] == "fixed" ? SunSettings::Mode::Fixed : SunSettings::Mode::Moving;
            }
            auto within = [&](const char* key, double lo, double hi, double& v) {
                if (!u.contains(key)) return;
                v = number(u[key], std::string("render.sun.") + key);
                if (!(v >= lo && v <= hi)) fail(std::string("render.sun.") + key, "out of range");
            };
            double minutes = z.cycleSeconds / 60.0;
            within("cycleMinutes", 0.1, 1440.0, minutes);
            z.cycleSeconds = minutes * 60.0;
            within("latitude", 0.0, 85.0, z.latitude);
            within("low", -45.0, 45.0, z.low);
            s.sun = z;
        }
        if (r.contains("soak")) {
            const json& k = r["soak"];
            onlyFields(k, "render.soak", {"copies", "churn", "seed", "compact", "floor", "poolBufferKiB"});
            SoakParams p;
            if (k.contains("poolBufferKiB"))
                p.poolBufferKiB = static_cast<std::uint64_t>(integer(k["poolBufferKiB"], "render.soak.poolBufferKiB", 64, 1L << 20));
            if (k.contains("copies")) p.copies = static_cast<int>(integer(k["copies"], "render.soak.copies", 1, 4000));
            if (k.contains("churn")) p.churn = number(k["churn"], "render.soak.churn");
            if (k.contains("seed")) p.seed = static_cast<std::uint64_t>(integer(k["seed"], "render.soak.seed", 0, 1L << 40));
            if (k.contains("compact")) p.compact = boolean(k["compact"], "render.soak.compact");
            if (k.contains("floor")) p.floor = number(k["floor"], "render.soak.floor");
            if (p.churn < 0.0 || p.floor < 0.0 || p.floor > 1.0) fail("render.soak", "churn must be ≥ 0 and floor in [0, 1]");
            s.soak = p;
        }
        if (r.contains("poolMemory")) {
            const std::string m = string(r["poolMemory"], "render.poolMemory");
            if (m != "device" && m != "host") fail("render.poolMemory", "\"" + m + "\" is not device | host");
            s.poolInHost = m == "host";
        }
        if (r.contains("moveEvery")) s.moveEvery = static_cast<int>(integer(r["moveEvery"], "render.moveEvery", 1, 1000));
        if (r.contains("anisotropy")) s.anisotropy = static_cast<float>(number(r["anisotropy"], "render.anisotropy"));
        if (r.contains("variants")) s.variants = boolean(r["variants"], "render.variants");
        if (r.contains("ao")) s.ao = boolean(r["ao"], "render.ao");
        if (r.contains("cull")) s.cull = boolean(r["cull"], "render.cull");
        if (r.contains("glassFrames")) s.glassFrames = boolean(r["glassFrames"], "render.glassFrames");
        if (r.contains("momentBias")) s.momentBias = static_cast<float>(number(r["momentBias"], "render.momentBias"));
        if (r.contains("faceOrder")) {
            const std::string o = string(r["faceOrder"], "render.faceOrder");
            const auto order = FaceOrder::parse(o);
            if (!order) fail("render.faceOrder", "\"" + o + "\" is not forward | reverse | shuffle:<seed>");
            s.faceOrder = *order;
        }
        if (r.contains("oitView")) s.oitView = static_cast<int>(integer(r["oitView"], "render.oitView", 0, 3));
        if (r.contains("mesher")) {
            const std::string m = string(r["mesher"], "render.mesher");
            const auto mesher = parseMesher(m);
            if (!mesher) fail("render.mesher", "\"" + m + "\" is not greedy | unmerged | per-cell");
            s.mesher = *mesher;
        }
    }
    if (j.contains("tools")) {
        const json& t = j["tools"];
        onlyFields(t, "tools", {"patch", "consume"});
        if (t.contains("patch")) s.patch = static_cast<int>(integer(t["patch"], "tools.patch", 1, 9));
        if (t.contains("consume")) s.consume = boolean(t["consume"], "tools.consume");
    }
    if (j.contains("events")) parseEvents(j["events"], s);
    if (j.contains("frames")) s.frames = integer(j["frames"], "frames", 1, 1L << 30);
    if (j.contains("checks")) parseChecks(j["checks"], s);
}

}  // namespace

std::optional<long> Scenario::runFrames(bool capturing) const {
    if (frames) return frames;
    if (!capturing) return std::nullopt;
    // v0.1.9's rule (tools/headless_check.sh), now the engine's.
    constexpr long kMinFrames = 60, kSettle = 20, kResizeSettle = 60;
    long last = kMinFrames;
    for (const ScenarioEvent& e : events)
        if (e.event.press) last = std::max(last, e.frame + kSettle);
    for (const CameraMove& m : cameraMoves) last = std::max(last, m.frame + kSettle);
    if (resizeFrame) last = std::max(last, *resizeFrame + kResizeSettle);
    return last;
}

std::optional<Scenario> parseScenario(std::string_view text, const std::string& directory, std::string& error) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) {
        error = "not valid JSON";
        return std::nullopt;
    }
    Scenario s;
    try {
        parseInto(j, s, directory, 0);
    } catch (const Error& e) {
        error = e.message;
        return std::nullopt;
    }
    return s;
}

std::optional<Scenario> loadScenario(const std::string& path, std::string& error) {
    std::ifstream in(path);
    if (!in) {
        error = "cannot read " + path;
        return std::nullopt;
    }
    std::stringstream text;
    text << in.rdbuf();
    auto s = parseScenario(text.str(), fs::path(path).parent_path().string(), error);
    if (s && s->generator == "empty" && !s->cameraPosSet) {
        error = "camera.pos: the chunk world has no default view; give camera.pos (and look), or include test-scene.json";
        s.reset();
    }
    if (!s) error = path + ": " + error;
    return s;
}

EditSet sceneEdits(const Scenario& s, const BlockRegistry& registry, std::vector<std::string>& warnings) {
    EditSet out;
    std::set<std::string> missing;
    for (const SceneOp& op : s.scene) {
        StateId state = kAirState;
        if (op.type != "air") {
            const auto t = registry.find(op.type);
            if (!t) {
                if (missing.insert(op.type).second)
                    warnings.push_back("no block type \"" + op.type + "\"; its scene operations are skipped");
                continue;
            }
            state = registry.state(*t, op.rotation);
        }
        for (auto z = op.from.z; z <= op.to.z; ++z)
            for (auto y = op.from.y; y <= op.to.y; ++y)
                for (auto x = op.from.x; x <= op.to.x; ++x) out.edits.push_back({{x, y, z}, state});
    }
    return out;
}

std::optional<int> keyFromName(std::string_view k) {
    if (k == "right_alt") return GLFW_KEY_RIGHT_ALT;  // the developer features' modifier
    if (k == "=") return GLFW_KEY_EQUAL;              // land
    if (k == ".") return GLFW_KEY_PERIOD;             // here: log the seed and camera
    if (k == "/") return GLFW_KEY_SLASH;              // with shift: teleport
    if (k.size() == 1 && k[0] >= 'a' && k[0] <= 'z') return GLFW_KEY_A + (k[0] - 'a');
    if (k.size() == 1 && k[0] >= 'A' && k[0] <= 'Z') return GLFW_KEY_A + (k[0] - 'A');
    if (k.size() == 1 && k[0] >= '0' && k[0] <= '9') return GLFW_KEY_0 + (k[0] - '0');
    if (k.size() >= 2 && k.size() <= 3 && (k[0] == 'F' || k[0] == 'f')) {
        int n = 0;
        for (char c : k.substr(1)) {
            if (c < '0' || c > '9') return std::nullopt;
            n = n * 10 + (c - '0');
        }
        if (n >= 1 && n <= 12) return GLFW_KEY_F1 + n - 1;
    }
    return std::nullopt;
}
