#include "internal/panel.hpp"
#include "internal/panel_paint.hpp"
#include <algorithm>

namespace retro {
using namespace panel_paint;

namespace {
constexpr unsigned perPage = 14;

}
void Panel::draw_discovery(SDL_Renderer* r, const Bus& bus) {
    auto text = [&](int x, int y, int c, const std::string& s) { label(r, x, y, c, s); };
    box(r, 544, 164, 534, 30, active);
    text(554, 175, teal, "AUTO DISCOVERY");
    text(714, 175, muted, busy ? "TESTING COPIES" : "FRAME " + num(report.frame));
    text(920, 175, ink, "TAB  MANUAL SCAN");
    if (tracked.slot < 0) {
        text(550, 227, amber,
             report.failed ? "Experiment unavailable in this scene"
                           : "Waiting for repeatable movement");
        text(550, 258, ink, "Play normally. Walk, turn and jump.");
        text(550, 285, muted, "Tests run in isolated copies, including alternate inputs.");
        text(550, 312, muted, "No verified position for the current sprite yet.");
        text(550, 339, muted, "TAB opens the manual scanner.");
        if (report.directional[0].address || report.directional[1].address) {
            text(550, 393, amber, "RAM responds to opposite inputs. Position unverified.");
            for (int i = 0; i < 2; ++i) {
                auto v = report.directional[i];
                if (v.address)
                    text(550, 425 + i * 30, ink,
                         std::string(i ? "UP/DOWN      " : "LEFT/RIGHT   ") + addr(v.address) +
                             "   " + num(8 * v.width) + "b    WRITE PC " + addr(v.writer));
            }
        }
    } else {
        text(550, 211, teal,
             "OBJ #" + num(tracked.slot) +
                 (tracked.second < 0 ? "" : " + #" + num(tracked.second)));
        text(710, 211, ink,
             "Q  NEXT ACTOR   " + num(actorIndex + 1) + "/" + num(report.actors.size()));
        text(948, 211, muted, num(report.trials) + " PROBES");
        text(550, 242, muted, "FIELD       ADDRESS   BITS  VALUE       READ PC   WRITE PC  TEST");
        int y = 266;
        auto signal = [&](const char* name, Signal v) {
            text(550, y, ink, name);
            if (!v.address)
                text(646, y, muted, "unknown");
            else {
                auto raw = bus.peek(v.address, v.width);
                int shade = v.evidence ? teal : amber;
                text(646, y, shade, addr(v.address));
                text(726, y, muted, num(v.width * 8));
                int32_t signedValue = v.width == 1   ? int8_t(raw)
                                      : v.width == 2 ? int16_t(raw)
                                                     : int32_t(raw);
                bool velocity = std::string_view(name).starts_with("Speed");
                text(774, y, ink,
                     velocity ? std::to_string(signedValue >> v.shift) : num(raw >> v.shift));
                text(870, y, muted, addr(v.reader));
                text(950, y, muted, addr(v.writer));
                text(1030, y, shade, v.evidence ? num(v.evidence) + "/2" : "?");
            }
            y += 25;
        };
        signal("X", tracked.position[0]);
        signal("Y", tracked.position[1]);
        signal("Speed X", tracked.velocity[0]);
        signal("Speed Y", tracked.velocity[1]);
        signal("Direction", tracked.direction);
        signal("Action", tracked.action);
        signal("HP / lives", tracked.health);
        signal("Camera X", tracked.camera[0]);
        signal("Camera Y", tracked.camera[1]);
        text(550, 505, teal, "TEST  Successful position shifts in two isolated trials");
        text(550, 530, amber, "?     Correlation only. Field meaning is unverified.");
        auto x = tracked.position[0].address, yAddr = tracked.position[1].address;
        if (x && yAddr)
            text(550, 555, ink,
                 "X/Y spacing " + num(std::max(x, yAddr) - std::min(x, yAddr)) +
                     " bytes   /   same structure possible");
    }
    auto list = [](const auto& ids) {
        std::string s;
        for (auto i : ids) {
            if (s.size() > 32) {
                s += " ...";
                break;
            }
            s += "#" + num(i) + " ";
        }
        return s.empty() ? "none" : s;
    };
    text(550, 593, ink, "OTHER OBJECTS   /   LAST SAMPLE");
    text(550, 616, muted, "Moving     " + list(report.moving));
    text(550, 638, muted, "Still      " + list(report.stationary));
    if (tracked.possibleThreat >= 0 || tracked.interaction >= 0) {
        if (tracked.possibleThreat >= 0)
            text(550, 670, amber, "Possible threat #" + num(tracked.possibleThreat) + " ?");
        if (tracked.interaction >= 0)
            text(795, 670, amber, "NPC or item #" + num(tracked.interaction) + " ?");
    } else
        text(550, 670, muted, "Movement alone cannot identify enemies or NPCs.");
}
void Panel::ram_click(int x, int y, const Bus& bus) {
    if (x < 544 || x >= 1080)
        return;
    if (y >= 50 && y < 82 && x >= 956) {
        ramOpen = false;
        return;
    }
    if (y >= 88 && y < 148) {
        axis = x < 812 ? 0 : 1;
        if (x >= 544 + 268 * axis + 228)
            watch[axis] = {};
        return;
    }
    if (!manualScan) {
        if (y >= 164 && y < 194)
            manualScan = true;
        if (y >= 198 && y < 230 && !report.actors.empty())
            actorIndex = (actorIndex + 1) % report.actors.size();
        return;
    }
    if (y >= 164 && y < 190) {
        if (x < 676) {
            search.begin(bus, target);
            ramStatus = "Snapshot taken. Run, move, pause, then filter.";
        } else if (x < 940) {
            unsigned width = 1u << ((x - 676) / 88);
            if (width == search.width)
                return;
            search = {};
            search.width = width;
            ramStatus = "Width changed. Take a new snapshot.";
        } else {
            search.signedValues = !search.signedValues;
            return;
        }
        ramPage = 0;
    }
    if (y >= 200 && y < 262) {
        if (!search.started()) {
            ramStatus = "Start with NEW SCAN.";
            return;
        }
        unsigned index = y < 231 ? (x - 544) / 134 : 4 + (x >= 812);
        if (search.narrow(bus, target, RamSearch::Filter(index))) {
            ramPage = 0;
            ramStatus = search.rows.empty() ? "No matches. Start again with NEW SCAN."
                                            : "Filtered. Next comparison starts here.";
        } else
            ramStatus = "Select the same sprite and move it before matching.";
    }
    if (y >= 354 && y < 354 + 20 * int(perPage)) {
        auto index = ramPage * perPage + (y - 354) / 20;
        if (index < search.rows.size()) {
            watch[axis] = {search.rows[index].address, search.width};
            ramStatus = "Pinned a candidate. Movement alone is not proof.";
            axis ^= 1;
        }
    }
    if (y >= 648 && y < 688) {
        if (x < 676 && ramPage)
            --ramPage;
        if (x >= 948 && (ramPage + 1) * perPage < search.rows.size())
            ++ramPage;
    }
}
void Panel::draw_ram(SDL_Renderer* r, const Bus& bus) {
    auto text = [&](int x, int y, int c, const std::string& s) { label(r, x, y, c, s); };
    auto button = [&](int x, int y, int w, const std::string& s, bool on = false) {
        box(r, x, y, w - 4, 26, on ? teal : active);
        text(x + 10, y + 9, on ? surface : ink, s);
    };
    box(r, 528, 48, 568, 647, surface);
    text(546, 63, teal, "PLAYER  /  RAM INSPECTOR");
    button(956, 54, 128, "D  ROM MAP");
    for (int i = 0; i < 2; ++i) {
        int x = 544 + 268 * i;
        auto pin = watch[i];
        auto detected = tracked.position[i];
        bool known = !pin.address && detected.address;
        if (known)
            pin = {detected.address, detected.width};
        box(r, x, 88, 264, 60, active);
        if (i == axis)
            box(r, x, 88, 3, 60, teal);
        text(x + 10, 99, teal, i ? "Y" : "X");
        text(x + 32, 99, known ? teal : amber,
             known         ? "AUTO  " + num(detected.evidence) + "/2"
             : pin.address ? "CANDIDATE"
                           : "SEARCHING");
        if (watch[i].address)
            text(x + 232, 99, pink, "[x]");
        if (pin.address) {
            auto value = bus.peek(pin.address, pin.width) >> (known ? detected.shift : 0);
            text(x + 10, 124, ink,
                 addr(pin.address) + "   " + num(pin.width * 8) + "b   " + num(value));
        } else
            text(x + 10, 124, muted, "No address pinned");
    }
    if (!manualScan) {
        draw_discovery(r, bus);
        return;
    }
    button(544, 164, 132, "NEW SCAN", !search.started());
    for (unsigned i = 0; i < 3; ++i)
        button(676 + 88 * i, 164, 88, num(8 << i) + " BIT", search.width == (1u << i));
    button(940, 164, 140, search.signedValues ? "SIGNED" : "UNSIGNED");
    for (int i = 0; i < 4; ++i)
        button(544 + 134 * i, 200, 134, std::array{"CHANGED", "SAME", "INCREASED", "DECREASED"}[i]);
    button(544, 234, 268, "MATCH X / SPRITE + SCROLL");
    button(812, 234, 268, "MATCH Y / SPRITE + SCROLL");
    text(548, 277, muted, "TAB  AUTOMATIC DISCOVERY    /    SPACE  RUN OR PAUSE");
    text(548, 298, amber,
         ramStatus.empty() ? "Scan EWRAM + IWRAM. Click X or Y, then a result to pin." : ramStatus);
    text(548, 332, teal, "ADDRESS       PREVIOUS       SAMPLE          LIVE       PIN");
    for (unsigned i = 0; i < perPage; ++i) {
        unsigned index = perPage * ramPage + i;
        if (index >= search.rows.size())
            break;
        auto row = search.rows[index];
        int y = 354 + 20 * i;
        if (i % 2 == 0)
            box(r, 544, y, 532, 20, 0x1c2b41);
        auto live = bus.peek(row.address, search.width);
        text(548, y + 6, ink, addr(row.address));
        text(660, y + 6, muted, std::to_string(search.number(row.previous)));
        text(780, y + 6, ink, std::to_string(search.number(row.sample)));
        text(908, y + 6, live == row.sample ? ink : amber, std::to_string(search.number(live)));
        text(998, y + 6, teal, axis ? "SET Y" : "SET X");
    }
    if (!search.started()) {
        text(566, 397, ink, "1   NEW SCAN while standing still");
        text(566, 429, ink, "2   Move right, pause, then choose INCREASED");
        text(566, 461, ink, "3   Move left, pause, then choose DECREASED");
        text(566, 493, ink, "4   Stand still for a few frames and choose SAME");
        text(566, 545, muted, "For a jump, try DECREASED on the way up.");
        text(566, 573, muted, "Match results are candidates, not verified controls.");
    }
    button(544, 650, 132, "< PREVIOUS");
    button(948, 650, 132, "NEXT >");
    text(691, 659, ink,
         num(search.rows.size()) + " RESULTS   " + num(search.rows.empty() ? 0 : ramPage + 1) +
             "/" + num((search.rows.size() + perPage - 1) / perPage));
}
void Panel::update_player_target(const Bus& bus, std::span<const Video::Sprite> currentSprites) {
    if (pickPending) {
        pinned = pick_sprite(bus.video(), currentSprites, pickX, pickY);
        pickPending = false;
    }
    target = locate_player(bus, currentSprites, pinned);
    tracked = {};
    if (actorIndex >= report.actors.size())
        actorIndex = 0;
    for (unsigned n = 0; n < report.actors.size(); ++n) {
        unsigned index = (actorIndex + n) % report.actors.size();
        const auto& actor = report.actors[index];
        if (pinned >= 0 && pinned != actor.slot && pinned != actor.second)
            continue;
        auto found = track_actor(bus, currentSprites, actor);
        if (found.valid()) {
            tracked = actor;
            target = found;
            actorIndex = index;
            break;
        }
    }
}

void Panel::draw_player(SDL_Renderer* r, SDL_Texture* texture, const Bus& bus) {
    auto text = [&](int x, int y, int c, const std::string& s) { label(r, x, y, c, s); };
    box(r, 24, 615, 480 + extra, 80, surface);
    box(r, 24, 615, 3, 80, teal);
    text(114, 626, teal, "PLAYER");
    text(187, 626, pinned < 0 ? muted : amber, pinned < 0 ? "AUTO" : "PINNED");
    text(291 + extra, 626, teal, "D  PLAYER RAM   U  AUTO");
    if (target.valid()) {
        int left = 24 + extra / 2 + 2 * target.x, top = 48 + 2 * target.y;
        SDL_Rect clip{24, 48, 480 + extra, 320};
        SDL_SetRenderClipRect(r, &clip);
        for (int i : {0, 1})
            for (int j : {0, 1}) {
                int cx = left + (i ? 2 * target.w + 1 : -3), cy = top + (j ? 2 * target.h + 1 : -3);
                box(r, cx - (i ? 6 : 0), cy, 8, 2, teal);
                box(r, cx, cy - (j ? 6 : 0), 2, 8, teal);
            }
        SDL_SetRenderClipRect(r, nullptr);
        // Crop the displayed framebuffer so transformations and all parts
        // of a composite character are visible in the magnifier.
        int pad = extra / 4;
        int x0 = std::max(0, target.x + pad), y0 = std::max(0, target.y);
        int w = std::min(240 + 2 * pad, target.x + pad + target.w) - x0;
        int h = std::min(160, target.y + target.h) - y0;
        if (w > 0 && h > 0) {
            float scale = std::min(72.f / std::max(w, h), 6.f);
            SDL_FRect src{float(x0), float(y0), float(w), float(h)};
            SDL_FRect dst{68 - w * scale / 2, 655 - h * scale / 2, w * scale, h * scale};
            SDL_RenderTexture(r, texture, &src, &dst);
        }
        text(114, 648, ink,
             "SCREEN  X " + std::to_string(target.x) + "    Y " + std::to_string(target.y));
        text(343 + extra, 648, ink, num(target.w) + " x " + num(target.h) + " PX");
    } else {
        text(114, 648, muted,
             pinned < 0 ? "Auto scan: move or jump while playing."
                        : "Sprite inactive. Click to select another.");
    }
    for (int i = 0; i < 2; ++i) {
        auto pin = watch[i];
        unsigned shift = 0;
        if (!pin.address && tracked.position[i].address) {
            auto v = tracked.position[i];
            pin = {v.address, v.width};
            shift = v.shift;
        }
        std::string value =
            pin.address ? addr(pin.address) + "  " + num(bus.peek(pin.address, pin.width) >> shift)
                        : "---";
        text(114 + i * 190, 674, ink, std::string(i ? "Y  " : "X  ") + value);
    }
}

} // namespace retro
