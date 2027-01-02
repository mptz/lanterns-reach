#include "dev_overlays.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

#include <imgui.h>

#include "dev_ui.h"
#include "fatal.h"
#include "placement.h"
#include "telemetry.h"

namespace shader {
using namespace glm;
#include "heat.glsl"
}  // namespace shader

std::string itemName(const Item& item, const BlockRegistry& registry) {
    switch (item.kind) {
        case Item::Kind::Pick: return "pick";
        case Item::Kind::Wrench: return "wrench";
        case Item::Kind::Shovel: return "shovel";
        case Item::Kind::Container: return "container";
        case Item::Kind::Block: break;
    }
    return registry.def(item.block).name;
}

// Hotbar icons (placeholder, v0.1.8): a block slot shows one 16×16 face —
// its front (local −y) — at a whole-number scale times the DPI scale; a
// connected set shows its fully framed tile over its tint; tools show a
// letter.
constexpr float kIconScale = 4.0f;  // texels → points before DPI scaling; chosen by eye (3 at 16 texels: the same 48)

namespace {

char toolLetter(Item::Kind k) {
    switch (k) {
        case Item::Kind::Pick: return 'P';
        case Item::Kind::Wrench: return 'W';
        case Item::Kind::Shovel: return 'S';
        case Item::Kind::Container: return 'C';
        case Item::Kind::Block: break;
    }
    return '?';
}

// One hand's hotbar in its own lower corner (input/hotbars): the slots, a
// highlight on the selected one with its name centred above it (nudged only
// as far as needed to stay on screen), and the hand's planned action — the
// same planned edit a click applies.
void hotbarCorner(const Game& game, Hand h, const PlannedEdit& plan, const std::function<ImTextureID(std::uint32_t)>& icon) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float dpi = ImGui::GetStyle().FontScaleDpi;
    const float iconSize = std::round(static_cast<float>(kTextureSize) * kIconScale * dpi);
    const float pad = std::round(4.0f * dpi), margin = std::round(10.0f * dpi);
    const Hotbar& bar = game.hands.bar(h);
    const bool left = h == Hand::Left;
    const auto count = static_cast<float>(std::max<std::size_t>(bar.slots().size(), 1));
    const float width = count * (iconSize + pad) + pad;
    const float lineH = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 size(std::max(width, 0.0f), iconSize + 2.0f * pad + 2.0f * lineH + pad);
    const ImVec2 pos(left ? margin : display.x - margin - size.x, display.y - margin - size.y);

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.0f);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoFocusOnAppearing |
                                        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoBackground;
    if (ImGui::Begin(left ? "hotbar left" : "hotbar right", nullptr, kFlags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 frame = ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.55f));
        const ImU32 gold = ImGui::GetColorU32(ImVec4(1.0f, 0.7f, 0.1f, 1.0f));
        const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
        const float top = pos.y + lineH;  // the label line above the slots
        // The planned action, under the slots, aligned to the outer edge.
        const std::string action = std::string(left ? "LMB " : "RMB ") + (h == game.hands.main() ? "main" : "off") +
                                   " -> " + plan.action;
        const ImVec2 actionSize = ImGui::CalcTextSize(action.c_str());
        const float actionY = top + iconSize + 2.0f * pad + pad * 0.5f;
        const float actionX = left ? pos.x : std::max(0.0f, pos.x + size.x - actionSize.x);
        dl->AddRectFilled(ImVec2(pos.x, top), ImVec2(pos.x + width, top + iconSize + 2.0f * pad), frame, pad);
        DevUi::nearestSampler(dl);
        for (std::size_t i = 0; i < bar.slots().size(); ++i) {
            const Item& item = bar.slots()[i];
            const ImVec2 a(pos.x + pad + static_cast<float>(i) * (iconSize + pad), top + pad);
            const ImVec2 b(a.x + iconSize, a.y + iconSize);
            if (item.kind == Item::Kind::Block) {
                const BlockDef& def = game.registry.def(item.block);
                std::uint32_t layer = def.faceLayer[orient::NegY];
                ImU32 tint = IM_COL32_WHITE;
                if (def.faceSet[orient::NegY] == VariantSet::Connected) {
                    layer += kEdgeN | kEdgeE | kEdgeS | kEdgeW;  // the fully framed tile
                    const glm::vec3 t = glm::exp(-def.translucency->absorption);  // one block's transmittance
                    tint = ImGui::GetColorU32(ImVec4(t.x, t.y, t.z, 1.0f));
                    dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(t.x, t.y, t.z, 0.8f)));
                }
                if (const ImTextureID tex = icon(layer)) dl->AddImage(tex, a, b, ImVec2(0, 0), ImVec2(1, 1), tint);
            } else {
                dl->AddRectFilled(a, b, ImGui::GetColorU32(ImVec4(0.18f, 0.18f, 0.2f, 0.9f)));
                const char letter[2] = {toolLetter(item.kind), 0};
                const float fontSize = iconSize * 0.6f;
                const ImVec2 ls = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, letter);
                dl->AddText(ImGui::GetFont(), fontSize, ImVec2(a.x + (iconSize - ls.x) * 0.5f, a.y + (iconSize - ls.y) * 0.5f),
                            text, letter);
            }
        }
        DevUi::linearSampler(dl);
        // The selection: a gold border and the name above, or "bare" over
        // the whole bar.
        const int sel = bar.selected();
        float labelCentre = pos.x + width * 0.5f;
        std::string label = "bare";
        if (!bar.isBare() && sel >= 0) {
            const ImVec2 a(pos.x + pad + static_cast<float>(sel) * (iconSize + pad), top + pad);
            dl->AddRect(ImVec2(a.x - 2.0f, a.y - 2.0f), ImVec2(a.x + iconSize + 2.0f, a.y + iconSize + 2.0f), gold, 0.0f,
                        std::max(2.0f, std::round(2.0f * dpi)));
            labelCentre = a.x + iconSize * 0.5f;
            label = itemName(bar.slots()[static_cast<std::size_t>(sel)], game.registry);
        }
        // Drawn on the foreground list so it can sit outside this window,
        // clamped to the screen.
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        const float lx = std::clamp(labelCentre - ts.x * 0.5f, 0.0f, std::max(0.0f, display.x - ts.x));
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        fg->AddRectFilled(ImVec2(lx - pad, top - lineH), ImVec2(lx + ts.x + pad, top - lineH + ts.y), frame, pad);
        fg->AddText(ImVec2(lx, top - lineH), gold, label.c_str());
        fg->AddRectFilled(ImVec2(actionX - pad, actionY), ImVec2(actionX + actionSize.x + pad, actionY + actionSize.y), frame, pad);
        fg->AddText(ImVec2(actionX, actionY), text, action.c_str());
    }
    ImGui::End();
}

// `plans`: each hand's planned edit this frame (indexed by Hand), computed
// once and shared with the preview.
}  // namespace

void hud(const Game& game, const std::optional<RayHit>& target, const std::array<PlannedEdit, kHandCount>& plans,
         const std::function<ImTextureID(std::uint32_t)>& icon) {
    hotbarCorner(game, Hand::Left, plans[static_cast<std::size_t>(Hand::Left)], icon);
    hotbarCorner(game, Hand::Right, plans[static_cast<std::size_t>(Hand::Right)], icon);
    // Status at the bottom centre: preview, the container's mode, the
    // orientation choice, the target.
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - 10.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.6f);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                        ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("HUD", nullptr, kFlags)) {
        const Item* held = game.mainItem();
        ImGui::Text("preview %s (Q)", game.preview ? "on" : "off");
        if (held && held->kind == Item::Kind::Container)
            ImGui::Text("container mode: %s (M cycles)", placementModeName(game.settings.container.mode));
        if (held && held->kind == Item::Kind::Block && game.latch.count(held->block))
            ImGui::TextUnformatted("orientation chosen (X held)");
        // No coordinates here (input/no-player-coordinates): just the block's
        // name. Cell, face, canonical index and distance are in F4.
        if (target) ImGui::Text("target: %s", game.registry.def(game.registry.states().type(target->state)).name.c_str());
        else ImGui::TextDisabled("target: none in reach");
    }
    ImGui::End();
}


// Always on: a small crosshair at the screen center, where the targeting ray
// goes. Light with a dark outline so it reads on any background.
void crosshair() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 c(std::floor(display.x * 0.5f) + 0.5f, std::floor(display.y * 0.5f) + 0.5f);
    constexpr float kArm = 8.0f, kGap = 2.0f;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    for (const auto& [color, width] : {std::pair{IM_COL32(0, 0, 0, 160), 3.0f}, std::pair{IM_COL32(255, 255, 255, 230), 1.0f}}) {
        draw->AddLine(ImVec2(c.x - kArm, c.y), ImVec2(c.x - kGap, c.y), color, width);
        draw->AddLine(ImVec2(c.x + kGap, c.y), ImVec2(c.x + kArm, c.y), color, width);
        draw->AddLine(ImVec2(c.x, c.y - kArm), ImVec2(c.x, c.y - kGap), color, width);
        draw->AddLine(ImVec2(c.x, c.y + kGap), ImVec2(c.x, c.y + kArm), color, width);
    }
}

namespace {

constexpr ImGuiWindowFlags kPanelFlags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;

// The characters a number column holds: room for a counter's or a
// histogram's largest values (e.g. 123456789, 12345.678).
constexpr int kNumberChars = 10;

// A tab of a screen's (dev_views.h tabsOf), selected while a scenario's
// `view.tabs` asks for it, until it has been drawn.
bool tabItem(DevViews& views, Screen screen, const char* name) {
    const std::optional<std::size_t> k = tabNamed(screen, name);
    FATAL_UNLESS(k.has_value(), "dev views: a tab missing from its screen's list (dev_views.cpp)");
    const auto s = static_cast<std::size_t>(screen);
    const bool asked = views.pendingTab[s] == k;
    const bool open = ImGui::BeginTabItem(name, nullptr, asked ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None);
    if (open && asked) {
        views.pendingTab[s].reset();
        views.tabDrawn[s] = true;
    }
    return open;
}

// F1's smoothed columns, refreshed kNowRefreshHz times a second rather than
// every frame (a value redrawn every frame can't be
// read, and 6 Hz reads well; attic/stats.md, section 6): each metric's
// value as of the last refresh. A stat's is its exponentially weighted mean
// and standard deviation (Registry::now, nowStddev), a counter's its total,
// a gauge's its value.
constexpr double kNowRefreshHz = 6.0;
std::array<double, telemetry::kMaxMetrics> gShownNow{}, gShownSd{};
std::array<bool, telemetry::kMaxMetrics> gShownHas{};
double gShownAt = -1.0;

void refreshShownNow(const telemetry::Registry& reg) {
    const double t = ImGui::GetTime();
    if (gShownAt >= 0.0 && t - gShownAt < 1.0 / kNowRefreshHz) return;
    gShownAt = t;
    using telemetry::Kind;
    for (std::uint32_t i = 0; i < reg.size(); ++i) switch (reg.kind(i)) {
            case Kind::Counter:
                gShownNow[i] = static_cast<double>(reg.total(telemetry::CounterId{i}));
                gShownHas[i] = true;
                break;
            case Kind::Gauge:
                gShownNow[i] = reg.value(telemetry::GaugeId{i});
                gShownHas[i] = true;
                break;
            case Kind::Stat:
                gShownNow[i] = reg.now(telemetry::StatId{i});
                gShownSd[i] = reg.nowStddev(telemetry::StatId{i});
                gShownHas[i] = reg.hasNow(telemetry::StatId{i});
                break;
        }
}

constexpr int kColumns = 6;  // metric, now, sd, max, over, unit

// A metric's row in the F1 dashboard: its value now (refreshShownNow) and,
// for stats, the smoothed standard deviation, then the last second's max
// and its values over each limit in that second (exact, so a window).
// Microseconds are shown in milliseconds.
void metricRow(const telemetry::Registry& reg, std::uint32_t i) {
    using telemetry::Kind;
    using telemetry::Window;
    const std::string& unit = reg.unit(i);
    const bool us = unit == "us";
    const double scale = us ? 1e-3 : 1.0;
    const char* shown = us ? "ms" : unit.c_str();
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(reg.name(i).c_str());
    ImGui::TableNextColumn();
    // Numbers right-aligned at a fixed width (the font is monospace), so a
    // column stays put as magnitudes change.
    const double now = gShownNow[i];
    switch (reg.kind(i)) {
        case Kind::Counter:
            if (us) ImGui::Text("%*.1f", kNumberChars, now * scale);  // a time's total (v0.2.25: wasted work)
            else ImGui::Text("%*.0f", kNumberChars, now);
            break;
        case Kind::Gauge:
            if (us) {
                ImGui::Text("%*.1f", kNumberChars, now * scale);
                break;
            }
            // Whole values (counts, bytes) in full while they fit; others in
            // four significant digits.
            if (now == std::floor(now) && std::abs(now) < 1e9) ImGui::Text("%*.0f", kNumberChars, now);
            else ImGui::Text("%*.4g", kNumberChars, now);
            break;
        case Kind::Stat: {
            const telemetry::StatId id{i};
            for (double v : {now, gShownSd[i]}) {
                if (gShownHas[i]) ImGui::Text("%*.3f", kNumberChars, v * scale);
                else ImGui::TextDisabled("%*s", kNumberChars, "-");
                ImGui::TableNextColumn();
            }
            const telemetry::Summary& h = reg.window(id, Window::Second);
            if (h.count() > 0) ImGui::Text("%*.3f", kNumberChars, static_cast<double>(h.max()) * scale);
            else ImGui::TextDisabled("%*s", kNumberChars, "-");
            ImGui::TableNextColumn();
            const telemetry::Limits& limits = reg.limits(id);
            std::string over;
            for (std::uint32_t k = 0; k < limits.size; ++k) over += (k ? " / " : "") + std::to_string(h.over(k));
            ImGui::TextUnformatted(over.c_str());
            break;
        }
    }
    ImGui::TableSetColumnIndex(kColumns - 1);
    ImGui::TextUnformatted(shown);
}

// Every metric whose name starts with one of `prefixes` and with none of
// `excluded` (unless it is one of `kept`), in a table, in the order they
// were registered. The number columns have fixed widths.
void metricTable(const char* id, std::initializer_list<const char*> prefixes, std::initializer_list<const char*> excluded = {},
                 std::initializer_list<const char*> kept = {}) {
    const telemetry::Registry& reg = telemetry::registry();
    if (!ImGui::BeginTable(id, kColumns, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) return;
    const float number = ImGui::CalcTextSize(std::string(static_cast<std::size_t>(kNumberChars), '0').c_str()).x;
    // The names' column as wide as the longest name registered, so every
    // table's columns line up, in every tab.
    float names = 0.0f;
    for (std::uint32_t i = 0; i < reg.size(); ++i) names = std::max(names, ImGui::CalcTextSize(reg.name(i).c_str()).x);
    ImGui::TableSetupColumn("metric", ImGuiTableColumnFlags_WidthFixed, names);
    for (const char* h : {"now", "sd", "max"}) ImGui::TableSetupColumn(h, ImGuiTableColumnFlags_WidthFixed, number);
    ImGui::TableSetupColumn("over");
    ImGui::TableSetupColumn("unit");
    ImGui::TableHeadersRow();
    auto starts = [&](std::uint32_t i, std::initializer_list<const char*> list) {
        for (const char* p : list)
            if (reg.name(i).rfind(p, 0) == 0) return true;
        return false;
    };
    auto named = [&](std::uint32_t i) {
        for (const char* n : kept)
            if (reg.name(i) == n) return true;
        return false;
    };
    for (std::uint32_t i = 0; i < reg.size(); ++i)
        if (starts(i, prefixes) && (!starts(i, excluded) || named(i))) metricRow(reg, i);
    ImGui::EndTable();
}

std::string kib(std::uint64_t bytes) {
    char b[32];
    std::snprintf(b, sizeof b, "%.1f", static_cast<double>(bytes) / 1024.0);
    return b;
}

// F1's terrain tab (v0.2.18 c): memory by tree and node size, the
// Cartographer's requests, then the terrain's metrics.
void terrainTab(const std::function<SurveyorDraw::Memory()>& terrainMemory) {
    telemetry::Registry& reg = telemetry::registry();
    // Memory: worked out by walking the trees, at most twice a second while
    // the tab shows.
    static SurveyorDraw::Memory memory;
    static double memoryAt = -1.0;
    if (terrainMemory && (memoryAt < 0.0 || ImGui::GetTime() - memoryAt >= 0.5)) {
        memory = terrainMemory();
        memoryAt = ImGui::GetTime();
    }
    if (!terrainMemory) ImGui::TextDisabled("no terrain in this scenario");
    ImGui::SeparatorText("memory (KiB; CPU: records, occupancy, sub-cube meshes fine and coarse; GPU: the mesh pool)");
    if (terrainMemory && ImGui::BeginTable("terrain memory", 10, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        for (const char* h : {"tree", "size", "cell", "nodes", "records", "occupancy", "fine", "coarse", "probes", "VRAM"})
            ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        SurveyorDraw::MemoryRow total;
        for (const SurveyorDraw::MemoryRow& r : memory.rows) {
            const bool cube = r.kind == cartographer::NodeKind::Cube;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(cube ? "3D" : "2D");
            ImGui::TableNextColumn();
            ImGui::Text("%8lld", static_cast<long long>(std::int64_t{1} << r.log2Size));
            ImGui::TableNextColumn();
            if (cube && r.log2Size >= cartographer::kChunkLog2) ImGui::Text("%5lld", static_cast<long long>(std::int64_t{1} << (r.log2Size - cartographer::kChunkLog2)));
            ImGui::TableNextColumn();
            ImGui::Text("%6d", r.nodes);
            for (std::size_t v : {r.recordBytes, r.occupancyBytes, r.fineBytes, r.coarseBytes}) {
                ImGui::TableNextColumn();
                ImGui::Text("%9s", kib(v).c_str());
            }
            ImGui::TableNextColumn();
            ImGui::Text("%6d", r.probes);
            ImGui::TableNextColumn();
            ImGui::Text("%9s", kib(r.vram).c_str());
            total.nodes += r.nodes, total.probes += r.probes, total.recordBytes += r.recordBytes, total.occupancyBytes += r.occupancyBytes;
            total.fineBytes += r.fineBytes, total.coarseBytes += r.coarseBytes, total.vram += r.vram;
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted("all");
        ImGui::TableNextColumn();
        ImGui::TableNextColumn();
        ImGui::TableNextColumn();
        ImGui::Text("%6d", total.nodes);
        for (std::size_t v : {total.recordBytes, total.occupancyBytes, total.fineBytes, total.coarseBytes}) {
            ImGui::TableNextColumn();
            ImGui::Text("%9s", kib(v).c_str());
        }
        ImGui::TableNextColumn();
        ImGui::Text("%6d", total.probes);
        ImGui::TableNextColumn();
        ImGui::Text("%9s", kib(total.vram).c_str());
        ImGui::EndTable();
        ImGui::Text("the tree's slabs (every slot, live or free): %s KiB", kib(memory.slabBytes).c_str());
        ImGui::Text("the Cartographer's key cache: %zu regions, %s KiB", memory.keyRegions, kib(memory.keyBytes).c_str());
    }
    // The Cartographer's requests over the run window (since the warm-up,
    // or the reset), by kind and by node size: time to run each generate.
    ImGui::SeparatorText("Cartographer requests (time to run; since the warm-up or the reset)");
    if (ImGui::SmallButton("reset")) reg.restartRun();
    ImGui::SameLine();
    ImGui::TextDisabled("(restarts every metric's run window)");
    if (const auto keys = reg.find("worldgen.request.needs_keys"))
        ImGui::Text("answered \"needs keys\": %llu", static_cast<unsigned long long>(reg.value(telemetry::CounterId{*keys})));
    bool anyRequests = false;
    for (std::uint32_t i = 0; i < reg.size() && !anyRequests; ++i)
        anyRequests = reg.kind(i) == telemetry::Kind::Stat && reg.name(i).rfind("worldgen.request.", 0) == 0 &&
                      reg.window(telemetry::StatId{i}, telemetry::Window::Run).count() > 0;
    if (!anyRequests) ImGui::TextDisabled("none since the warm-up or the reset");
    else if (ImGui::BeginTable("cartographer requests", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        for (const char* h : {"request", "count", "mean ms", "sd ms", "max ms"}) ImGui::TableSetupColumn(h);
        ImGui::TableHeadersRow();
        for (std::uint32_t i = 0; i < reg.size(); ++i) {
            const std::string& name = reg.name(i);
            if (reg.kind(i) != telemetry::Kind::Stat || name.rfind("worldgen.request.", 0) != 0) continue;
            const telemetry::Summary& s = reg.window(telemetry::StatId{i}, telemetry::Window::Run);
            if (s.count() == 0) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(name.substr(17, name.size() - 17 - 3).c_str());  // worldgen.request.<what>_us
            ImGui::TableNextColumn();
            ImGui::Text("%8llu", static_cast<unsigned long long>(s.count()));
            for (double v : {s.mean(), s.stddev(), static_cast<double>(s.max())}) {
                ImGui::TableNextColumn();
                ImGui::Text("%9.3f", v * 1e-3);
            }
        }
        ImGui::EndTable();
    }
    ImGui::SeparatorText("the terrain's metrics");
    metricTable("terrain", {"terrain."}, {"terrain.build."});
}

// F1's goals tab (v0.2.25 d: their own tab, goal work not being the
// terrain's): the goal actors by state and their totals, the
// terrain's requests and the work wasted on them, the Dispenser's pulls,
// reclamation.
void goalsTab() {
    ImGui::SeparatorText("goal actors by state (registered, not yet freed; the terrain's goal source)");
    metricTable("goals now", {"goals."}, {"goals.total."});
    ImGui::SeparatorText("goal actors since the start");
    metricTable("goals total", {"goals.total."});
    ImGui::SeparatorText("the terrain's requests (wasted: run, then dropped as withdrawn)");
    metricTable("terrain goals", {"terrain.build."});
    {
        const telemetry::Registry& reg = telemetry::registry();
        const std::optional<std::uint32_t> run = reg.find("terrain.build.run_us"), dropped = reg.find("terrain.build.dropped_us");
        if (run && dropped && gShownNow[*run] > 0.0)
            ImGui::Text("wasted work: %.2f%% of the requests' time", 100.0 * gShownNow[*dropped] / gShownNow[*run]);
        else ImGui::TextDisabled("wasted work: no requests' time yet");
    }
    ImGui::SeparatorText("the Dispenser");
    metricTable("dispenser", {"dispenser."});
    ImGui::SeparatorText("reclamation (grace periods: G's steps since a cleanup was retired)");
    metricTable("reclaim", {"reclaim."});
}

}  // namespace

// F1: the stats dashboard over the registry, a tab per subsystem.
void statsScreen(DevViews& views, const VkContext& ctx, const Camera& camera, const FrameOptions& frame,
                 const IntentionFrame& input, const std::function<SurveyorDraw::Memory()>& terrainMemory) {
    views.drawn(Screen::Stats);
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (ImGui::Begin(info(Screen::Stats).title, nullptr, kPanelFlags)) {
        ImGui::Text("Beacon %s  |  GPU %s  |  validation %s", BEACON_VERSION, ctx.gpuName.c_str(), ctx.validation ? "on" : "off");
        // The frame rate (1 / the smoothed frame time), and the last
        // second's worst frame and frames over 16.7 ms (engine.frame_us's
        // first limit; attic/stats.md).
        const telemetry::Registry& reg = telemetry::registry();
        refreshShownNow(reg);
        if (const auto id = reg.find("engine.frame_us")) {
            const telemetry::Summary& s = reg.window(telemetry::StatId{*id}, telemetry::Window::Second);
            if (gShownHas[*id] && gShownNow[*id] > 0.0)
                ImGui::Text("%.0f fps  (last second: worst frame %.1f ms; %llu over 16.7 ms)", 1e6 / gShownNow[*id],
                            static_cast<double>(s.max()) * 1e-3, static_cast<unsigned long long>(s.over(0)));
        }
        ImGui::TextDisabled("tau %.1f s, refresh %.0f Hz, max/over 1 s", telemetry::kNowTauSeconds, kNowRefreshHz);
        if (ImGui::BeginTabBar("stats tabs")) {
            if (tabItem(views, Screen::Stats, "frame")) {
                // The GPU's total here; its passes in the next tab.
                metricTable("frame", {"engine.", "render.", "telemetry."},
                            {"render.gpu.", "render.records_", "render.drawn.", "render.occluded."}, {"render.gpu.all_passes_us"});
                ImGui::EndTabItem();
            }
            // The GPU's fine-grained metrics (their own tab,
            // out of the frame tab, which keeps their total): each pass's
            // time, in the pipeline's order, and what was drawn, culled and
            // occluded.
            if (tabItem(views, Screen::Stats, "render")) {
                ImGui::SeparatorText("passes (GPU time, the pipeline's order)");
                metricTable("gpu passes", {"render.gpu."});
                ImGui::SeparatorText("draws (items and geometry)");
                metricTable("gpu draws", {"render.records_", "render.drawn.", "render.occluded."});
                ImGui::EndTabItem();
            }
            if (tabItem(views, Screen::Stats, "meshes & pool")) {
                metricTable("meshes", {"mesh.", "pool.", "soak."});
                ImGui::EndTabItem();
            }
            if (tabItem(views, Screen::Stats, "world")) {
                const WorldPos& p = camera.position;
                ImGui::Text("camera (f64)  %.4f  %.4f  %.4f", p.x, p.y, p.z);
                // Facing: yaw from east (+x) toward north
                // (+y), pitch up; and a scenario's "look" 100 ahead.
                {
                    constexpr double kDeg = 180.0 / 3.14159265358979323846;
                    double yawDeg = std::fmod(camera.yaw * kDeg, 360.0);
                    if (yawDeg < 0.0) yawDeg += 360.0;
                    static constexpr const char* kCompass[] = {"E", "NE", "N", "NW", "W", "SW", "S", "SE"};
                    const char* compass = kCompass[static_cast<int>(std::floor((yawDeg + 22.5) / 45.0)) % 8];
                    ImGui::Text("facing  yaw %.1f° (%s)  pitch %+.1f°", yawDeg, compass, camera.pitch * kDeg);
                    const WorldPos look = p + camera.forward() * 100.0;
                    ImGui::Text("look (100 ahead)  %.1f  %.1f  %.1f", look.x, look.y, look.z);
                }
                ImGui::Text("buffer view: %s", debugViewName(frame.view));
                std::string on;
                for (std::size_t f = 0; f < kFeatureCount; ++f)
                    if (views.on(static_cast<Feature>(f))) on += std::string(on.empty() ? "" : ", ") + info(static_cast<Feature>(f)).name;
                ImGui::Text("features on: %s", on.empty() ? "none" : on.c_str());
                ImGui::EndTabItem();
            }
            if (tabItem(views, Screen::Stats, "terrain")) {
                terrainTab(terrainMemory);
                ImGui::EndTabItem();
            }
            if (tabItem(views, Screen::Stats, "goals")) {
                goalsTab();
                ImGui::EndTabItem();
            }
            if (tabItem(views, Screen::Stats, "input")) {
                std::string stack;
                for (const std::string& c : input.contexts) stack += (stack.empty() ? "" : " > ") + c;
                ImGui::Text("contexts: %s", stack.c_str());
                ImGui::Text("move fwd %+.0f right %+.0f up %+.0f%s", input.forward, input.right, input.up, input.fast ? "  fast" : "");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

// F3: tuning panels in tabs (release the mouse with Esc to use them).
void tuningScreen(DevViews& views, LightingSettings& ls, Sun& sun, double now, std::size_t lightCount, OitSettings& oit, HazeSettings& haze,
                  FaceOrder& order, bool& reorder, SurveyorRules* terrain, bool& terrainChanged, Camera& camera) {
    views.drawn(Screen::Tuning);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 10.0f, 10.0f), ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (!ImGui::Begin(info(Screen::Tuning).title, nullptr, kPanelFlags)) {
        ImGui::End();
        return;
    }
    if (ImGui::BeginTabBar("tuning tabs")) {
        if (tabItem(views, Screen::Tuning, "lighting")) {
            ImGui::SliderFloat("exposure (EV)", &ls.exposureEv, -6.0f, 6.0f, "%+.2f");
            ImGui::SliderFloat("sun", &ls.sun, 0.0f, 3.0f, "%.2f");
            ImGui::SliderFloat("ambient", &ls.ambient, 0.0f, 0.5f, "%.3f");
            ImGui::Checkbox("voxel AO", &ls.ao);
            ImGui::SliderFloat("AO on direct light", &ls.aoDirect, 0.0f, 1.0f, "%.2f");
            {
                // The sun (sun.h): fixed, or moving round the sky with world time.
                SunSettings ss = sun.settings();
                bool moving = ss.mode == SunSettings::Mode::Moving;
                float minutes = static_cast<float>(ss.cycleSeconds / 60.0);
                float latitude = static_cast<float>(ss.latitude), low = static_cast<float>(ss.low);
                bool changed = ImGui::Checkbox("sun moving", &moving);
                changed |= ImGui::SliderFloat("sun's cycle (minutes)", &minutes, 0.1f, 120.0f, "%.1f", ImGuiSliderFlags_Logarithmic);
                changed |= ImGui::SliderFloat("sun's latitude", &latitude, 0.0f, 85.0f, "%.1f°");
                changed |= ImGui::SliderFloat("sun's lowest", &low, -30.0f, 30.0f, "%.1f°");
                if (changed) {
                    ss.mode = moving ? SunSettings::Mode::Moving : SunSettings::Mode::Fixed;
                    ss.cycleSeconds = std::max(6.0, static_cast<double>(minutes) * 60.0);
                    ss.latitude = latitude;
                    ss.low = low;
                    sun.set(ss, now);
                }
                const glm::vec3 l = sun.toLight(now);
                const double degrees = 180.0 / std::numbers::pi;
                const double azimuth = std::fmod(std::atan2(l.x, l.y) * degrees + 360.0, 360.0);
                ImGui::Text("sun %.1f° high, bearing %.0f° (0 north, 90 east)", std::asin(std::clamp(l.z, -1.0f, 1.0f)) * degrees, azimuth);
            }
            ImGui::SliderFloat("point lights ×", &ls.pointScale, 0.0f, 4.0f, "%.2f");
            // v0.2.15 step d2: coarse blocks lit toward their slope with distance.
            ImGui::SliderFloat("slope normals from", &ls.slopeStart, 0.0f, 4096.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("slope normals full at", &ls.slopeEnd, 0.0f, 4096.0f, "%.0f", ImGuiSliderFlags_Logarithmic);
            for (Feature f : {Feature::LightGizmos, Feature::Heatmap}) {
                bool on = views.on(f);
                const std::string label = std::string(info(f).title) + " (Right Alt+" + info(f).mnemonic + ")";
                if (ImGui::Checkbox(label.c_str(), &on)) views.toggle(f);
            }
            ImGui::Text("%zu point lights from lamp blocks (max %u)", lightCount, Renderer::kMaxPointLights);
            if (views.on(Feature::Heatmap)) {
                // The present pass's ramp (shaders/heat.glsl).
                ImGui::TextUnformatted("lights covering a pixel:");
                ImDrawList* draw = ImGui::GetWindowDrawList();
                const ImVec2 at = ImGui::GetCursorScreenPos();
                constexpr int kMax = static_cast<int>(Renderer::kMaxPointLights);
                for (int i = 1; i <= kMax; ++i) {
                    const glm::vec3 rgb = shader::heat(static_cast<float>(i) / kMax);
                    const float r = rgb.r, g = rgb.g, b = rgb.b;
                    const ImVec2 min(at.x + static_cast<float>(i - 1) * 14.0f, at.y);
                    draw->AddRectFilled(min, ImVec2(min.x + 13.0f, min.y + 13.0f), ImGui::GetColorU32(ImVec4(r, g, b, 1.0f)));
                }
                ImGui::Dummy(ImVec2(14.0f * kMax, 14.0f));
                ImGui::Text("1%*s%d", 14 * kMax / 7 - 2, "", kMax);
            }
            ImGui::EndTabItem();
        }
        if (tabItem(views, Screen::Tuning, "haze")) {
            // v0.2.15 step a: h = (1 − e^(−r/L)) / (1 − e^(−F/L)), 1 from F
            // on; the view radius is 2¹⁷ (131,072).
            ImGui::SliderFloat("full at F", &haze.full, 1000.0f, 2.0f * HazeSettings::kViewRadius, "%.0f",
                               ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("scale L", &haze.scale, 100.0f, 2.0f * HazeSettings::kViewRadius, "%.0f",
                               ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("tint strength", &haze.tint, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("blur strength", &haze.blur, 0.0f, 1.0f, "%.2f");
            const float denom = 1.0f - std::exp(-haze.full / std::max(haze.scale, 1.0f));
            auto hAt = [&](float r) { return r >= haze.full ? 1.0f : (1.0f - std::exp(-r / std::max(haze.scale, 1.0f))) / denom; };
            ImGui::Text("h at 1,024: %.3f  8,192: %.3f  32,768: %.3f  131,072: %.3f", hAt(1024.0f), hAt(8192.0f),
                        hAt(32768.0f), hAt(131072.0f));
            if (ImGui::Button("defaults")) haze = HazeSettings{};
            ImGui::EndTabItem();
        }
        if (tabItem(views, Screen::Tuning, "translucency")) {
            ImGui::RadioButton("image", &oit.view, 0);
            ImGui::SameLine();
            ImGui::RadioButton("absorbance", &oit.view, 1);
            ImGui::SameLine();
            ImGui::RadioButton("moments b1 b2", &oit.view, 2);
            ImGui::SameLine();
            ImGui::RadioButton("moments b3 b4", &oit.view, 3);
            ImGui::SliderFloat("moment bias", &oit.momentBias, 1e-9f, 1e-2f, "%.1e", ImGuiSliderFlags_Logarithmic);
            ImGui::SliderFloat("overestimation", &oit.overestimation, 0.0f, 1.0f, "%.2f");
            ImGui::Checkbox("glass frames", &oit.glassFrames);
            int kind = static_cast<int>(order.kind);
            const char* kinds[] = {"as built", "forward", "reverse", "shuffle"};
            ImGui::Combo("face order", &kind, kinds, 4);
            int seed = static_cast<int>(order.seed);
            if (kind == 3) ImGui::InputInt("seed", &seed);
            if (kind != static_cast<int>(order.kind) || static_cast<std::uint64_t>(seed) != order.seed) {
                order = {static_cast<FaceOrder::Kind>(kind), static_cast<std::uint64_t>(std::max(seed, 0))};
                reorder = true;
            }
            if (ImGui::Button("re-sort from here")) reorder = true;
            ImGui::EndTabItem();
        }
        // The rungs (octree stage 4b): one radius, each coarser band twice the
        // one inside it; the 2D's handover and the 3D's reach on their own.
        // Applied on release (a re-plan).
        if (terrain && tabItem(views, Screen::Tuning, "terrain")) {
            double* values[] = {&terrain->rungRadius, &terrain->handover, &terrain->reach3D};
            const char* labels[] = {"rung radius (1-unit band)", "handover (the 2D's)", "3D reach"};
            const double lo = 32.0, hi = 8192.0;
            for (int i = 0; i < 3; ++i) {
                ImGui::SliderScalar(labels[i], ImGuiDataType_Double, values[i], &lo, &hi, "%.0f", ImGuiSliderFlags_Logarithmic);
                if (ImGui::IsItemDeactivatedAfterEdit()) terrainChanged = true;
            }
            ImGui::Text("bands: 1, 2, 4, 8, 16 units to %.0f, %.0f, %.0f, %.0f, %.0f", terrain->rungBand(0), terrain->rungBand(1),
                        terrain->rungBand(2), terrain->rungBand(3), terrain->rungBand(4));
            ImGui::EndTabItem();
        }
        if (tabItem(views, Screen::Tuning, "movement")) {
            // Free flight's speed (v0.2.34): up to ten times the default, to
            // see how the terrain keeps up, and to get about.
            const double lo = 1.0, hi = Camera::kMaxSpeedScale;
            ImGui::SliderScalar("fly speed", ImGuiDataType_Double, &camera.speedScale, &lo, &hi, "%.1fx", ImGuiSliderFlags_Logarithmic);
            ImGui::Text("%.0f units/s, %.0f with Caps Lock or Right Ctrl", Camera::baseSpeed(false) * camera.speedScale,
                        Camera::baseSpeed(true) * camera.speedScale);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

// F4: what is under the crosshair (the targeting readout grown into a panel).
void inspectorScreen(DevViews& views, const std::optional<RayHit>& target, const BlockRegistry& registry) {
    views.drawn(Screen::Inspector);
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 10.0f, ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.75f);
    if (ImGui::Begin(info(Screen::Inspector).title, nullptr, kPanelFlags)) {
        if (target) {
            const StateTable& states = registry.states();
            int face = -1;
            for (int f = 0; f < orient::kFaceCount; ++f)
                if (orient::faceNormal(static_cast<orient::Face>(f)) == target->normal) face = f;
            const BlockDef& def = registry.def(states.type(target->state));
            ImGui::Text("block %s", def.name.c_str());
            ImGui::Text("cell (%lld, %lld, %lld)", static_cast<long long>(target->cell.x), static_cast<long long>(target->cell.y),
                        static_cast<long long>(target->cell.z));
            auto chunkOf = [](std::int64_t v) { return v >= 0 ? v / 64 : -((-v + 63) / 64); };
            ImGui::Text("chunk (%lld, %lld, %lld)", static_cast<long long>(chunkOf(target->cell.x)),
                        static_cast<long long>(chunkOf(target->cell.y)), static_cast<long long>(chunkOf(target->cell.z)));
            ImGui::Text("state #%u, canonical orientation #%d (%s)", static_cast<unsigned>(target->state.value),
                        states.orientation(target->state), orient::symmetry(def.symmetry).keyword);
            ImGui::Text("face %s", face < 0 ? "inside" : orient::kFaceNames[static_cast<std::size_t>(face)]);
            ImGui::Text("distance %.2f blocks (reach %.0f)", target->distance, kReach);
        } else {
            ImGui::Text("no target within %.0f blocks", kReach);
        }
    }
    ImGui::End();
}

// F5: every screen and feature with its key, searchable; toggles them and
// binds the favourite keys F6-F10 to screens.
void launcherScreen(DevViews& views) {
    views.drawn(Screen::Launcher);
    static char filter[64] = "";
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.5f),
                            ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin(info(Screen::Launcher).title, nullptr, kPanelFlags)) {
        ImGui::InputTextWithHint("##filter", "search", filter, sizeof filter);
        auto matches = [](const char* a, const char* b) {
            if (!filter[0]) return true;
            const std::string f(filter);
            return std::string(a).find(f) != std::string::npos || std::string(b).find(f) != std::string::npos;
        };
        ImGui::SeparatorText("screens");
        for (std::size_t i = 0; i < kScreenCount; ++i) {
            const auto s = static_cast<Screen>(i);
            if (!matches(info(s).name, info(s).about)) continue;
            ImGui::PushID(static_cast<int>(i));
            bool shown = views.shown(s);
            if (ImGui::Checkbox(info(s).title, &shown)) views.toggle(s);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", info(s).about);
            ImGui::PopID();
        }
        ImGui::SeparatorText("features (Right Alt + letter)");
        for (std::size_t i = 0; i < kFeatureCount; ++i) {
            const auto f = static_cast<Feature>(i);
            if (!matches(info(f).name, info(f).about)) continue;
            ImGui::PushID(100 + static_cast<int>(i));
            bool on = views.on(f);
            const std::string label = std::string(1, info(f).mnemonic) + "  " + info(f).title;
            if (ImGui::Checkbox(label.c_str(), &on)) views.toggle(f);
            ImGui::SameLine();
            ImGui::TextDisabled("%s", info(f).about);
            ImGui::PopID();
        }
        ImGui::SeparatorText("favourites");
        for (int k = 0; k < kFavouriteCount; ++k) {
            ImGui::PushID(200 + k);
            std::optional<Screen>& fav = views.favourites[static_cast<std::size_t>(k)];
            const std::string label = "F" + std::to_string(kFirstFavouriteKey + k);
            ImGui::SetNextItemWidth(160.0f);
            if (ImGui::BeginCombo(label.c_str(), fav ? info(*fav).title : "(none)")) {
                if (ImGui::Selectable("(none)", !fav)) fav.reset();
                for (std::size_t i = 0; i < kScreenCount; ++i)
                    if (ImGui::Selectable(info(static_cast<Screen>(i)).title, fav == static_cast<Screen>(i))) fav = static_cast<Screen>(i);
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
    }
    ImGui::End();
}

// While Right Alt is held: each feature's letter and whether it is on.
void featureLegend(const DevViews& views) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - 60.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.8f);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    if (ImGui::Begin("Features (Right Alt)", nullptr, kFlags)) {
        for (std::size_t i = 0; i < kFeatureCount; ++i) {
            const auto f = static_cast<Feature>(i);
            const bool on = views.on(f);
            ImGui::TextColored(on ? ImVec4(0.5f, 1.0f, 0.5f, 1.0f) : ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "%c  %-20s %s",
                               info(f).mnemonic, info(f).title, on ? "on" : "off");
        }
    }
    ImGui::End();
}

// Right Alt+I: the mapping-context stack and the intentions fired recently.
void inputOverlay(DevViews& views, const IntentionFrame& f, const FiredLog& log, double now) {
    views.drawn(Feature::Input);
    ImGui::SetNextWindowPos(ImVec2(10.0f, ImGui::GetIO().DisplaySize.y * 0.45f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.65f);
    if (ImGui::Begin("Input (Right Alt+I)", nullptr,
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav)) {
        std::string stack;
        for (const std::string& c : f.contexts) stack += (stack.empty() ? "" : " > ") + c;
        ImGui::Text("contexts: %s", stack.c_str());
        ImGui::Text("move fwd %+.0f right %+.0f up %+.0f%s", f.forward, f.right, f.up, f.fast ? "  fast" : "");
        ImGui::Text("use held: left %s  right %s", f.useHeld[0] ? "yes" : "no", f.useHeld[1] ? "yes" : "no");
        ImGui::Separator();
        ImGui::TextUnformatted("fired (newest first):");
        for (const auto& [t, s] : log.entries) ImGui::Text("  %5.2fs ago  %s", now - t, s.c_str());
    }
    ImGui::End();
}

// Right Alt+O: the targeted block's local axes (from its stored, canonical rotation)
// and its symmetry keyword + canonical index at the block.
void orientationOverlay(const RayHit& target, const BlockRegistry& registry, const Renderer& renderer,
                        const Camera& camera, std::vector<DebugLine>& lines) {
    const orient::Mat3i& m = orient::group().matrix[registry.states().orientation(target.state)];
    const WorldPos c = cellCenter(target.cell);
    const glm::vec3 colors[3] = {{1.0f, 0.05f, 0.05f}, {0.05f, 1.0f, 0.05f}, {0.1f, 0.25f, 1.0f}};
    for (std::size_t axis = 0; axis < 3; ++axis) {  // column `axis` = where local axis `axis` points
        const glm::dvec3 dir(m[0][axis], m[1][axis], m[2][axis]);
        lines.push_back({c, c + dir * 1.0, colors[axis]});
    }
    const BlockDef& def = registry.def(registry.states().type(target.state));
    const glm::vec4 clip = renderer.viewProjection(camera) *
                           glm::vec4(rebase(c + glm::dvec3(0.0, 0.0, 0.85), camera.position).v, 1.0f);
    if (clip.w <= Camera::kNear) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 at((clip.x / clip.w * 0.5f + 0.5f) * display.x, (clip.y / clip.w * 0.5f + 0.5f) * display.y);
    char text[96];
    std::snprintf(text, sizeof text, "%s\n%s #%d", def.name.c_str(), orient::symmetry(def.symmetry).keyword,
                  registry.states().orientation(target.state));
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 min(at.x - size.x * 0.5f - 3.0f, at.y - size.y - 3.0f), max(at.x + size.x * 0.5f + 3.0f, at.y);
    draw->AddRectFilled(min, max, IM_COL32(0, 0, 0, 170), 3.0f);
    draw->AddText(ImVec2(min.x + 3.0f, min.y + 1.5f), IM_COL32(255, 255, 255, 255), text);
}

// Right Alt+T: the ray, the hit face's outline and normal, the hit point, and the
// hit-point regions the placement rule reads (quadrants → nearest vertex,
// diagonals → nearest edge), with the selected vertex and edge highlighted.
void targetingOverlay(const Camera& camera, const std::optional<RayHit>& target, std::vector<DebugLine>& lines) {
    const glm::dvec3 fwd = camera.forward();
    const WorldPos end = target ? target->point : camera.position + fwd * kReach;
    lines.push_back({camera.position + glm::dvec3(0.0, 0.0, -0.05), end, {1.0f, 1.0f, 1.0f}});

    // The readout (cell, face, distance) is the F4 inspector's.
    if (!target || target->normal == glm::ivec3(0)) return;
    const glm::ivec3 n = target->normal;
    const glm::dvec3 nd(n), R(placement::faceRight(n)), U(placement::faceUp(n));
    const WorldPos fc = cellCenter(target->cell) + nd * 0.505;  // just off the face
    auto at = [&](double u, double v) { return fc + R * (u - 0.5) + U * (v - 0.5); };
    const glm::vec3 outline(0.2f, 1.0f, 1.0f), region(0.25f, 0.45f, 0.5f), pick(1.0f, 0.3f, 0.9f);
    lines.push_back({at(0, 0), at(1, 0), outline});
    lines.push_back({at(1, 0), at(1, 1), outline});
    lines.push_back({at(1, 1), at(0, 1), outline});
    lines.push_back({at(0, 1), at(0, 0), outline});
    lines.push_back({at(0.5, 0), at(0.5, 1), region});  // quadrants: nearest vertex
    lines.push_back({at(0, 0.5), at(1, 0.5), region});
    lines.push_back({at(0, 0), at(1, 1), region});      // diagonals: nearest edge
    lines.push_back({at(1, 0), at(0, 1), region});
    lines.push_back({fc, fc + nd * 0.5, {1.0f, 0.9f, 0.2f}});  // normal
    const glm::dvec2 uv = placement::faceCoords(target->point - (cellCenter(target->cell) + nd * 0.5), n);
    const WorldPos hp = at(uv.x, uv.y);
    lines.push_back({hp + R * -0.06, hp + R * 0.06, pick});
    lines.push_back({hp + U * -0.06, hp + U * 0.06, pick});
    // The vertex and edge the rule would pick (ties as in placement.cpp).
    const WorldPos vtx = at(uv.x >= 0.5 ? 1 : 0, uv.y >= 0.5 ? 1 : 0);
    lines.push_back({vtx, vtx + nd * 0.25, pick});
    const double d[4] = {uv.x, 1.0 - uv.x, uv.y, 1.0 - uv.y};
    int best = 0;
    for (int i = 1; i < 4; ++i)
        if (d[i] < d[best]) best = i;
    const WorldPos ea[4] = {at(0, 0), at(1, 0), at(0, 0), at(0, 1)}, eb[4] = {at(0, 1), at(1, 1), at(1, 0), at(1, 1)};
    lines.push_back({ea[best] + nd * 0.01, eb[best] + nd * 0.01, pick});
}

namespace {

// The 12 edges of the axis-aligned box [lo, lo + extent].
void boxEdges(const WorldPos& lo, const glm::dvec3& extent, const glm::vec3& color, std::vector<DebugLine>& lines) {
    for (int axis = 0; axis < 3; ++axis)
        for (int a = 0; a < 2; ++a)
            for (int b = 0; b < 2; ++b) {
                glm::dvec3 p(0.0), q(0.0);
                p[(axis + 1) % 3] = q[(axis + 1) % 3] = a * extent[(axis + 1) % 3];
                p[(axis + 2) % 3] = q[(axis + 2) % 3] = b * extent[(axis + 2) % 3];
                q[axis] = extent[axis];
                lines.push_back({lo + p, lo + q, color});
            }
}
void boxEdges(const WorldPos& lo, double size, const glm::vec3& color, std::vector<DebugLine>& lines) {
    boxEdges(lo, glm::dvec3(size), color, lines);
}

}  // namespace

// Right Alt+B: a chunk's bounds.
void boundsOverlay(const ChunkId& chunk, std::vector<DebugLine>& lines) {
    boxEdges(cellCorner(chunkOrigin(chunk.coord)), kChunkSize, {0.9f, 0.5f, 0.1f}, lines);
}

void terrainNodesOverlay(const SurveyorDraw& view, const std::vector<TerrainNodeId>& drawn, std::vector<DebugLine>& lines) {
    const Terrain& t = view.terrain();
    for (TerrainNodeId id : drawn) {
        const TerrainNode& n = t.node(id);
        const double size = static_cast<double>(std::int64_t{1} << n.box.log2Size);
        const WorldPos lo{static_cast<double>(n.box.min.x), static_cast<double>(n.box.min.y), static_cast<double>(n.box.min.z)};
        if (n.box.kind == cartographer::NodeKind::Cube) {
            boxEdges(lo, size, {0.9f, 0.2f, 0.9f}, lines);
            continue;
        }
        // A box from the surface's lowest to its highest over the footprint
        // (as sampled), up to sea level where any of it is under the sea
        // (the 2D draws the water's top there).
        const double bottom = n.surface().low;
        const double top = bottom < cartographer::terra::kSeaLevel ? std::max(n.surface().high, cartographer::terra::kSeaLevel) : n.surface().high;
        boxEdges({lo.x, lo.y, bottom}, {size, size, top - bottom}, {0.2f, 0.9f, 1.0f}, lines);
    }
}


// The preview outline: a cell's 12 edges, inflated so they sit just outside
// its faces (chosen by eye: visible, not detached).
constexpr double kOutlineInflate = 0.01;  // blocks, on each side

void outlineCell(const CellPos& c, const glm::vec3& color, std::vector<DebugLine>& lines) {
    boxEdges(cellCorner(c) + glm::dvec3(-kOutlineInflate), 1.0 + 2.0 * kOutlineInflate, color, lines);
}

// Right Alt+E: the raw edit set of the main hand's planned edit (cell, before →
// after), and the tool settings (shovel fill, the container, the latch).
void editSetOverlay(Game& game, const PlannedEdit& plan) {
    const BlockRegistry& reg = game.registry;
    auto stateText = [&](StateId st) {
        if (st == kAirState) return std::string("air");
        return reg.def(reg.states().type(st)).name + " #" + std::to_string(reg.states().orientation(st));
    };
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.8f);
    if (ImGui::Begin("Edit set & tools (Right Alt+E)", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing)) {
        ImGui::Text("%s", plan.action.c_str());
        ImGui::Text("%zu edits (fill %zu, cut %zu, blocked %zu)", plan.edits.edits.size(), plan.fill, plan.cut, plan.blocked);
        std::size_t shown = 0;
        for (const Edit& e : plan.edits.edits) {
            if (++shown > 24) {
                ImGui::TextDisabled("… %zu more", plan.edits.edits.size() - 24);
                break;
            }
            ImGui::Text("  (%lld, %lld, %lld)  %s -> %s", static_cast<long long>(e.cell.x), static_cast<long long>(e.cell.y),
                        static_cast<long long>(e.cell.z), stateText(game.world.probe(e.cell)).c_str(),
                        stateText(e.state).c_str());
        }
        ImGui::Separator();
        // Tool settings (creative unless "consume counts" is on).
        auto typeCombo = [&](const char* label, BlockTypeId& t, bool softOnly) {
            const char* current = t == kAirType ? "(empty)" : reg.def(t).name.c_str();
            if (ImGui::BeginCombo(label, current)) {
                if (!softOnly && ImGui::Selectable("(empty)", t == kAirType)) t = kAirType;
                for (std::size_t i = 0; i < reg.defs().size(); ++i) {
                    const auto id = static_cast<BlockTypeId>(i);
                    if (softOnly && !isSoft(reg, id)) continue;
                    if (ImGui::Selectable(reg.def(id).name.c_str(), t == id)) t = id;
                }
                ImGui::EndCombo();
            }
        };
        typeCombo("shovel fill", game.settings.shovelFill, true);
        ContainerState& box = game.settings.container;
        for (std::size_t i = 0; i < box.slots.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::SetNextItemWidth(140.0f);
            typeCombo("##type", box.slots[i].type, false);
            ImGui::SameLine();
            int count = static_cast<int>(box.slots[i].count);
            ImGui::SetNextItemWidth(90.0f);
            if (ImGui::InputInt("count", &count)) box.slots[i].count = static_cast<std::uint32_t>(std::max(count, 0));
            ImGui::PopID();
        }
        if (ImGui::BeginCombo("container mode", placementModeName(box.mode))) {
            for (int m = 0; m < kPlacementModeCount; ++m)
                if (ImGui::Selectable(placementModeName(static_cast<PlacementMode>(m)), static_cast<int>(box.mode) == m))
                    box.mode = static_cast<PlacementMode>(m);
            ImGui::EndCombo();
        }
        ImGui::SliderInt("patch N", &box.patch, 1, 9);
        ImGui::Checkbox("consume counts (survival rule)", &box.consume);
        ImGui::Text("draws: %llu (the in-order cursor and RNG state; advances per block placed)",
                    static_cast<unsigned long long>(box.draws));
        ImGui::Separator();
        ImGui::TextUnformatted("orientation choice (while X is held):");
        for (const auto& [type, rot] : game.latch) ImGui::Text("  %s -> #%d", reg.def(type).name.c_str(), rot);
        if (game.latch.empty()) ImGui::TextDisabled("  none");
    }
    ImGui::End();
}


// --check-absorbance: scripted views of the test scene. Each case looks at a
// known arrangement; the OIT absorbance at the center pixel is read back and
// compared with Beer–Lambert, σ × the analytic chord of that pixel's ray
