#include "idfm_app.h"

#include "board_bus.h"
#include "board_metro.h"
#include "board_rer.h"
#include "board_tram.h"
#include "board_transilien.h"
#include "idfm_model.h"
#include "prim_client.h"
#include "referential.h"
#include "selection.h"

#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/wifi/wifi_common.h"
#include <globals.h>

namespace {

// Traffic messages change rarely: fetch them once every N departure fetches (saves API quota).
constexpr uint8_t MESSAGES_EVERY_N_FETCHES = 5;
// A click forces a refresh, but not more often than this (API quota).
constexpr uint32_t MIN_MANUAL_REFRESH_MS = 10000;

// Drops encoder steps accumulated while a board was shown: Bruce's next menu would apply
// them all at once on its first pass and jump away from the current entry.
void flushEncoder() {
#ifdef HAS_ENCODER
    RotaryNetSteps = 0;
#endif
}

// ---------------------------------------------------------------------------------------
// Background fetch: a refresh (NTP, HTTPS, JSON) blocks for seconds, up to tens of seconds on
// a poor network. It runs in its own FreeRTOS task so the board keeps animating and the back
// button leaves at once. At most one fetch runs at a time (prim_client state is shared): a
// fetch abandoned by leaving the board finishes in the background and is reaped later.
// ---------------------------------------------------------------------------------------
struct FetchJob {
    Line query;          // line sent to PRIM (empty id: every line of the stop)
    Line line;           // line chosen by the user
    Stop stop;
    bool withMessages;   // also fetch the traffic messages
    BoardData result;    // starts as a copy of the board data: a failure keeps the old departures
    bool messagesOk = false;
    volatile bool done = false; // set last by the worker; the job is then owned by the UI again
};

FetchJob *g_job = nullptr; // running or finished, not yet collected
bool g_jobMine = false;    // g_job was started by the board currently shown

void runFetch(FetchJob &job) {
    primFetchDepartures(job.query, job.stop, job.result);
    job.result.line = job.line; // primFetchDepartures() copies the query line
    if (job.withMessages) job.messagesOk = primFetchTrafficMessages(job.line, job.result);
    job.done = true;
}

#ifndef IDFM_SIMULATOR
void fetchTask(void *arg) {
    runFetch(*static_cast<FetchJob *>(arg));
    vTaskDelete(nullptr);
}
#endif

// Starts a fetch (synchronous in the simulator, or if the task cannot be created).
void startFetch(FetchJob *job) {
    g_job = job;
    g_jobMine = true;
#ifndef IDFM_SIMULATOR
    // HTTPS (mbedTLS) and ArduinoJson need a large stack.
    if (xTaskCreate(fetchTask, "idfmFetch", 16384, job, 1, nullptr) == pdPASS) return;
    log_w("idfm: fetch task not created, fetching synchronously");
#endif
    runFetch(*job);
}

// Frees a finished fetch left behind by a board the user already left.
void reapAbandonedFetch() {
    if (g_job && !g_jobMine && g_job->done) {
        delete g_job;
        g_job = nullptr;
    }
}

// Short blocking message screen, dismissed by any key.
void showMessage(const char *title, const String &line1, const String &line2 = "") {
    drawMainBorderWithTitle(title);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.setTextSize(FP);
    tft.setCursor(10, 40);
    tft.print(line1);
    tft.setCursor(10, 60);
    tft.print(line2);
    tft.setCursor(10, 100);
    tft.print("Press any key to go back");
    while (!check(AnyKeyPress)) { delay(50); }
}

// ---------------------------------------------------------------------------------------
// Board renderers, one per transport mode (same lifecycle for every board)
// ---------------------------------------------------------------------------------------
struct BoardRenderer {
    void (*draw)(const BoardData &, time_t, uint8_t);
    void (*tick)(const BoardData &, time_t);
    void (*release)();
    uint8_t (*scrollShown)();        // scroll offset clamped by the last draw
    void (*sampleData)(BoardData &); // offline demo data (nullptr: the board has its own demo)
    void (*offlineDemo)();
    uint8_t visibleRows; // items shown at once, bounds the encoder scrolling
    bool allLines;       // multi-line board: query every line of the stop (bus shelters)
    size_t (*itemCount)(); // scrollable items when they are not departures (nullptr: departures)
};

void rerSample(BoardData &out) { primMockDepartures(out); }

const BoardRenderer &rendererFor(TransportMode mode) {
    static const BoardRenderer rer = {rerBoardDraw,   rerBoardTick,   rerBoardRelease, rerBoardScroll,
                                      rerSample,      rerBoardDemo,   RER_BOARD_ROWS,  false,
                                      nullptr};
    static const BoardRenderer metro = {metroBoardDraw, metroBoardTick, metroBoardRelease, metroBoardScroll,
                                        nullptr,        metroBoardDemo, 2,                 false,
                                        nullptr};
    static const BoardRenderer transilien = {
        transilienBoardDraw,       transilienBoardTick, transilienBoardRelease, transilienBoardScroll,
        transilienBoardSampleData, transilienBoardDemo, TRANSILIEN_BOARD_ROWS,  false,
        nullptr};
    static const BoardRenderer tram = {tramBoardDraw,       tramBoardTick, tramBoardRelease, tramBoardScroll,
                                       tramBoardSampleData, tramBoardDemo, TRAM_BOARD_ROWS,  false,
                                       nullptr};
    static const BoardRenderer bus = {busBoardDraw,       busBoardTick, busBoardRelease, busBoardScroll,
                                      busBoardSampleData, busBoardDemo, BUS_BOARD_ROWS,  true,
                                      busBoardRowCount};
    switch (mode) {
        case TransportMode::Metro: return metro;
        case TransportMode::Transilien: return transilien;
        case TransportMode::Tram: return tram;
        case TransportMode::Bus: return bus;
        default: return rer;
    }
}

// Multi-line boards: name and colour every line present in the departures (cached).
void resolveLines(BoardData &data) {
    for (const Departure &d : data.departures) {
        if (d.lineRef.isEmpty()) continue;
        bool known = false;
        for (const Line &l : data.lines) known = known || l.id == d.lineRef;
        if (known) continue;
        Line l;
        if (!idfmFindLine(d.lineRef, l)) { // unknown to the referential: PRIM name, default colours
            l.id = d.lineRef;
            l.shortName = d.lineName;
            l.mode = data.line.mode;
            l.color = 0;
            l.textColor = 0;
        }
        data.lines.push_back(l);
    }
}

// Live board for one line at one stop. Returns when the user presses Esc.
//   encoder: scroll departures · click: force refresh · Esc: back
void runBoard(const Line &line, const Stop &stop) {
    const BoardRenderer &board = rendererFor(line.mode);

    // A fetch left running by the previous board still uses the PRIM client: let it finish
    // (seconds at most) before reloading the configuration. Esc still goes back.
    g_jobMine = false;
    if (g_job && !g_job->done) {
        drawMainBorderWithTitle("IDFM Board");
        tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
        tft.setTextSize(FP);
        tft.setCursor(10, 40);
        tft.print("Requete precedente en cours...");
        while (!g_job->done) {
            if (check(EscPress)) return;
            delay(20);
        }
    }
    reapAbandonedFetch();

    if (!primLoadConfig()) {
        showMessage("IDFM Board", primConfigError(), "SD ou LittleFS: " PRIM_CONFIG_PATH);
        return;
    }
    if (!wifiConnected) {
        wifiConnectMenu();
        if (returnToMenu) return; // "Main Menu" chosen in Bruce's Wi-Fi list
        if (!wifiConnected) {
            showMessage("IDFM Board", "Pas de Wi-Fi", "Connexion annulee ou echouee");
            return;
        }
    }

    // Bus shelters show every line of the stop: query without the line filter.
    Line query = line;
    if (board.allLines) query.id = "";

    BoardData data;
    data.line = line;
    data.stop = stop;
    uint8_t scroll = 0;
    uint8_t fetchCount = 0;
    uint32_t nextFetchMs = 0; // fetch immediately
    uint32_t lastFetchMs = 0;
    const uint32_t periodMs = (uint32_t)primRefreshSeconds() * 1000UL;

    board.draw(data, primNow(), scroll); // "Chargement..." state

    while (true) {
        // Start a refresh in the background when due (one at a time).
        if (!g_job && (int32_t)(millis() - nextFetchMs) >= 0) {
            FetchJob *job = new FetchJob();
            job->query = query;
            job->line = line;
            job->stop = stop;
            job->withMessages = fetchCount++ % MESSAGES_EVERY_N_FETCHES == 0;
            job->result = data;
            startFetch(job);
        }
        // Collect a finished refresh.
        if (g_job && g_jobMine && g_job->done) {
            BoardData &r = g_job->result;
            data.departures = std::move(r.departures);
            data.fetchedAt = r.fetchedAt;
            data.error = r.error;
            if (g_job->messagesOk) data.messages = std::move(r.messages);
            delete g_job;
            g_job = nullptr;
            if (board.allLines) resolveLines(data);
            board.draw(data, primNow(), scroll);
            scroll = board.scrollShown();
            lastFetchMs = millis();
            nextFetchMs = lastFetchMs + periodMs;
        }

        if (check(EscPress)) break; // a running fetch is abandoned (reaped by the next board)
        if (check(NextPress)) {
            const size_t items = board.itemCount ? board.itemCount() : data.departures.size();
            if (scroll + board.visibleRows < items) scroll++;
            board.draw(data, primNow(), scroll);
            scroll = board.scrollShown(); // boards hide departed trains: keep the shown offset
        } else if (check(PrevPress)) {
            if (scroll > 0) scroll--;
            board.draw(data, primNow(), scroll);
            scroll = board.scrollShown();
        } else if (check(SelPress)) {
            if (!g_job && millis() - lastFetchMs >= MIN_MANUAL_REFRESH_MS) nextFetchMs = millis(); // manual refresh
        }

        board.tick(data, primNow());
        previousMillis = millis(); // a board is meant to be watched: keep Bruce from dimming it
        delay(20);
    }
    g_jobMine = false; // a fetch still running is abandoned: reaped by the next board
    reapAbandonedFetch();
    board.release();
    flushEncoder();
}

// Mode flow: line -> stop -> direction (platforms) -> board, one level back on Esc.
void runMode(TransportMode mode) {
    Line line;
    while (!returnToMenu && selectLine(mode, line)) {
        Stop stop;
        while (!returnToMenu && selectStop(line, stop)) {
            // selectDirection() needs no UI with 0 or 1 direction: back from the board then
            // returns straight to the stop list instead of looping.
            const bool directionMenu = stop.directions.size() > 1;
            Stop platform = stop;
            while (!returnToMenu && selectDirection(line, platform)) {
                runBoard(line, platform);
                if (!directionMenu) break;
            }
        }
    }
}

// ---------------------------------------------------------------------------------------
// Live demos: a preset line / stop / direction per mode, real API data
// ---------------------------------------------------------------------------------------
struct DemoPreset {
    TransportMode mode;
    const char *line;      // short name as in the referential
    const char *stop;      // ASCII, case-insensitive substring of the stop name
    uint8_t direction;     // index in Stop::directions (when the stop has some)
};

constexpr DemoPreset kDemoPresets[] = {
    {TransportMode::Rer,        "A",  "chatelet",      0},
    {TransportMode::Metro,      "4",  "chatelet",      0},
    {TransportMode::Transilien, "L",  "saint-lazare",  0},
    {TransportMode::Tram,       "T3a", "porte d'italie", 0},
    {TransportMode::Bus,        "72", "hotel de ville", 0},
};

String folded(const String &s) {
    String a = idfmAscii(s);
    a.toLowerCase();
    return a;
}

// Resolves the preset against the referential. False when the line is unknown.
bool findPresetLine(const std::vector<Line> &lines, const String &wanted, Line &out) {
    for (const Line &l : lines) {
        if (folded(l.shortName) == wanted) {
            out = l;
            return true;
        }
    }
    return false;
}

bool resolvePreset(const DemoPreset &p, Line &line, Stop &stop) {
    const String wanted = folded(p.line);
    bool found = false;
    std::vector<LineGroup> groups; // bus: ~1900 lines, scan group by group (low memory)
    if (idfmLoadLineGroups(p.mode, groups)) {
        for (size_t i = 0; i < groups.size() && !found; i++) {
            std::vector<Line> lines;
            idfmLoadGroupLines(p.mode, (int)i, lines);
            found = findPresetLine(lines, wanted, line);
        }
    } else {
        std::vector<Line> lines;
        idfmLoadLines(p.mode, lines);
        found = findPresetLine(lines, wanted, line);
    }
    if (!found) return false;

    std::vector<Stop> stops;
    idfmLoadStops(line, stops);
    if (stops.empty()) return false;
    stop = stops[stops.size() / 2]; // fallback: a stop in the middle of the line
    for (const Stop &s : stops) {
        if (folded(s.name).indexOf(p.stop) >= 0) {
            stop = s;
            break;
        }
    }
    if (!stop.directions.empty()) {
        const Direction &d = stop.directions[p.direction < stop.directions.size() ? p.direction : 0];
        stop.monitoringRef = d.monitoringRef;
        stop.direction = d.name;
    }
    return true;
}

} // namespace

void idfmLiveDemo(TransportMode mode) {
    const BoardRenderer &board = rendererFor(mode);
    for (const DemoPreset &p : kDemoPresets) {
        if (p.mode != mode) continue;
        Line line;
        Stop stop;
        if (primLoadConfig() && resolvePreset(p, line, stop)) {
            Serial.printf("[idfm] live demo: %s @ %s %s\n", line.shortName.c_str(), stop.name.c_str(),
                          stop.monitoringRef.c_str());
            runBoard(line, stop);
            return;
        }
        Serial.println(primHasConfig() ? "[idfm] demo preset not found in the referential: offline demo"
                                       : "[idfm] no API key: offline demo");
        break;
    }
    board.offlineDemo();
    flushEncoder();
}

void idfmOfflineDemo(TransportMode mode) {
    rendererFor(mode).offlineDemo();
    flushEncoder();
}

namespace {
// Bruce's loopOptions() returns after running the chosen entry: loop so that coming back
// from a mode (Esc in its line list) or a demo lands in this menu again, on the same entry.
// Esc here (-1) or Bruce's "Main Menu" (returnToMenu) leaves.
void menuLoop(std::vector<Option> &options, const char *title) {
    int index = 0;
    while (!returnToMenu) {
        index = loopOptions(options, MENU_TYPE_SUBMENU, title, index);
        if (index < 0) break;
    }
}
} // namespace

void idfm_setup() {
    std::vector<Option> demos = {
        {"Metro (direct)",      []() { idfmLiveDemo(TransportMode::Metro); }     },
        {"RER (direct)",        []() { idfmLiveDemo(TransportMode::Rer); }       },
        {"Transilien (direct)", []() { idfmLiveDemo(TransportMode::Transilien); }},
        {"Tram (direct)",       []() { idfmLiveDemo(TransportMode::Tram); }      },
        {"Bus (direct)",        []() { idfmLiveDemo(TransportMode::Bus); }       },
    };
    std::vector<Option> modes = {
        {"Metro",      []() { runMode(TransportMode::Metro); }     },
        {"RER",        []() { runMode(TransportMode::Rer); }       },
        {"Transilien", []() { runMode(TransportMode::Transilien); }},
        {"Tram",       []() { runMode(TransportMode::Tram); }      },
        {"Bus",        []() { runMode(TransportMode::Bus); }       },
        {"Demos",      [&demos]() { menuLoop(demos, "Demos"); }},
    };
    menuLoop(modes, "IDFM Board");
}
