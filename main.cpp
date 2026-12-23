#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <fstream>
#include <map>
using namespace geode::prelude;

struct Click { int down, up; };
static std::vector<Click> macro;
static std::map<int, int> windows;          // click index -> frames
static int tick = 0, cur = 0, offset = 0, dir = -1, good = 1;
static bool died = false, injecting = false, finished = false;
constexpr int MAXW = 12, AFTER = 240;       // search range, survive 1 s after click

static std::string mode() { return Mod::get()->getSettingValue<std::string>("mode"); }
static auto file(char const* n) { return Mod::get()->getSaveDir() / n; }

static void load() {
    macro.clear(); windows.clear();
    std::ifstream m(file("macro.txt")); Click c;
    while (m >> c.down >> c.up) macro.push_back(c);
    std::ifstream w(file("windows.txt")); int i, n;
    while (w >> i >> n) windows[i] = n;
}
static void saveMacro() {
    std::ofstream m(file("macro.txt"));
    for (auto& c : macro) m << c.down << ' ' << c.up << '\n';
}
static void saveWindows() {
    std::ofstream w(file("windows.txt"));
    for (auto& [i, n] : windows) w << i << ' ' << n << '\n';
}

// edge e: click e/2, even = press, odd = release
static int edges() { return (int)macro.size() * 2; }
static int edgeTick(int e) { return e % 2 ? macro[e/2].up : macro[e/2].down; }
static bool valid(int e, int shift) {
    int t = edgeTick(e) + shift;
    if (t < 0) return false;
    if (e > 0 && t <= edgeTick(e - 1)) return false;
    return e + 1 >= edges() || t < edgeTick(e + 1);
}

// one trial ended: pick the next shift
static void nextTrial(bool ok) {
    if (ok) good++;
    bool more = ok && std::abs(offset) < MAXW && good <= MAXW;
    if (more) offset += dir;
    else if (dir < 0) { dir = 1; offset = 1; }
    else {
        windows[cur] = good; saveWindows();
        cur++; dir = -1; offset = -1; good = 1;
    }
}

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool p1) {
        auto m = mode();
        if ((m == "analyze" || m == "showcase") && !injecting) return;
        if (m == "record" && button == 1 && p1) {
            if (down) macro.push_back({tick, tick + 1});
            else if (!macro.empty()) macro.back().up = tick;
        }
        GJBaseGameLayer::handleButton(down, button, p1);
    }
    void processCommands(float dt, bool half, bool last) {
        auto m = mode();
        if (PlayLayer::get() && !half && (m == "analyze" || m == "showcase")) {
            injecting = true;
            for (int i = 0; i < (int)macro.size(); i++) {
                int s = (m == "analyze" && cur == i*2) ? offset : 0;
                int r = (m == "analyze" && cur == i*2+1) ? offset : 0;
                if (macro[i].down + s == tick) this->handleButton(true, 1, true);
                if (macro[i].up + r == tick) this->handleButton(false, 1, true);
            }
            injecting = false;
        }
        GJBaseGameLayer::processCommands(dt, half, last);
        if (!half) tick++;
    }
};

class $modify(FWLayer, PlayLayer) {
    struct Fields { CCLabelBMFont* text = nullptr; CCDrawNode* ring = nullptr; CCLabelBMFont* num = nullptr; int shown = -1; };

    bool init(GJGameLevel* level, bool a, bool b) {
        load(); cur = 0; dir = -1; offset = -1; good = 1; tick = 0; finished = false;
        if (!PlayLayer::init(level, a, b)) return false;
        if (mode() == "off") return true;
        if (mode() == "record") macro.clear();
        auto size = CCDirector::get()->getWinSize();
        m_fields->text = CCLabelBMFont::create("", "bigFont.fnt");
        m_fields->text->setAnchorPoint({0, 1});
        m_fields->text->setScale(.4f);
        m_fields->text->setPosition({5, size.height - 5});
        m_fields->num = CCLabelBMFont::create("", "bigFont.fnt");
        m_fields->num->setScale(.5f);
        m_fields->ring = CCDrawNode::create();
        this->addChild(m_fields->text, 1000);
        this->addChild(m_fields->ring, 1000);
        this->addChild(m_fields->num, 1000);
        return true;
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        if (mode() == "record") macro.clear();
        tick = 0; died = false; m_fields->shown = -1;
    }
    void destroyPlayer(PlayerObject* p, GameObject* obj) {
        if (mode() == "analyze" && obj != m_anticheatSpike) { died = true; return; }
        PlayLayer::destroyPlayer(p, obj);
    }
    void levelComplete() {
        if (mode() != "off") m_isTestMode = true;   // never save botted progress
        if (mode() == "record") saveMacro();
        if (mode() == "analyze") { died = false; finished = true; return; }
        PlayLayer::levelComplete();
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto f = m_fields.self();
        if (!f->text) return;
        static const int lo[] = {9, 7, 5, 4, 3, 2, 0};
        static const char* names[] = {"9-12", "7-8", "5-6", "4", "3", "2", "1"};
        static const ccColor3B col[] = {{130,110,255},{100,170,255},{100,220,100},{230,230,230},{240,240,100},{255,170,60},{255,80,70}};
        auto cat = [](int n) { int i = 0; while (n < lo[i]) i++; return i; };
        int count[7] = {}, latest = -1;
        for (int i = 0; i < edges() && edgeTick(i) <= tick; i++) {
            latest = i;
            if (windows.count(i) && windows[i] <= MAXW) count[cat(windows[i])]++;
        }
        std::string s;
        for (int i = 0; i < 7; i++) s += fmt::format("{}: {}\n", names[i], count[i]);
        s += fmt::format("{:.2f}%", this->getCurrentPercent());
        if (mode() == "analyze") s += fmt::format("\nclick {}/{} {} shift {}", cur/2 + 1, macro.size(), cur % 2 ? "release" : "press", offset);
        f->text->setString(s.c_str());
        if (mode() == "showcase" && latest != f->shown && windows.count(latest)) {
            f->shown = latest;
            int n = windows[latest];
            auto c = col[cat(n)];
            auto pos = m_objectLayer->convertToWorldSpace(m_player1->getPosition());
            f->ring->clear();
            f->ring->drawCircle(pos, 12, {0,0,0,0}, 3, ccc4FFromccc3B(c), 32);
            f->num->setString(fmt::format("{}", n).c_str());
            f->num->setColor(c);
            f->num->setPosition(pos + CCPoint{24, 0});
        }
    }
};

class $modify(CCScheduler) {
    void update(float dt) {
        auto pl = PlayLayer::get();
        if (!pl || mode() != "analyze" || pl->m_isPaused || cur >= edges())
            return CCScheduler::update(dt);
        int times = Mod::get()->getSettingValue<int64_t>("speed");
        for (int i = 0; i < times && cur < edges(); i++) {
            if (!valid(cur, offset)) { nextTrial(false); break; }
            CCScheduler::update(dt);
            bool passed = finished || tick > edgeTick(cur) + offset + AFTER;
            if (died || passed) {
                nextTrial(!died);
                finished = false;
                pl->resetLevel();
                break;
            }
        }
    }
};
