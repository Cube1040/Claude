// Message Glow
// Markiert in Levellisten (Recent-Tab, Suche, ...) die Creator-Namen von
// Accounts, die Nachrichten von allen erlauben.
//
// Ablauf:
//   1. Wird eine LevelCell aufgebaut, merkt sich der Mod die Account-ID des Creators.
//   2. Ein globaler Fetcher fragt nacheinander (mit Pause, um den GD-Server nicht
//      zu fluten) getGJUserInfo20.php ab und liest Key 18 (messageState) aus:
//        0 = Nachrichten von allen, 1 = nur Freunde, 2 = aus
//   3. Ergebnisse werden für die Spielsitzung gecacht; die Zelle prüft den Cache
//      regelmäßig und färbt den Namen ein, sobald das Ergebnis da ist.

#include <Geode/Geode.hpp>
#include <Geode/modify/LevelCell.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

#include <deque>
#include <unordered_map>

using namespace geode::prelude;

namespace {

constexpr auto USER_INFO_URL = "https://www.boomlings.com/database/getGJUserInfo20.php";
constexpr auto GD_SECRET = "Wmfd2893gb7";
constexpr int MESSAGE_STATE_KEY = 18;

enum class MsgState {
    Unknown,     // noch nie angefragt
    Pending,     // in der Warteschlange / Anfrage läuft
    All,         // Nachrichten von allen erlaubt
    FriendsOnly, // nur von Freunden
    Off,         // keine Nachrichten (oder Account existiert nicht)
    Error,       // Anfrage fehlgeschlagen (wird beim nächsten Laden erneut versucht)
};

MsgState parseUserInfo(std::string_view body) {
    if (body.empty()) return MsgState::Error;
    // "-1" = Account existiert nicht / gesperrt
    if (body.starts_with("-1")) return MsgState::Off;
    // Antwort ist "key:value:key:value:..."
    if (body.find(':') == std::string_view::npos) return MsgState::Error;

    auto parts = utils::string::split(body, ':');
    for (size_t i = 0; i + 1 < parts.size(); i += 2) {
        auto key = utils::numFromString<int>(parts[i]);
        if (!key || key.unwrap() != MESSAGE_STATE_KEY) continue;

        auto value = utils::numFromString<int>(parts[i + 1]);
        if (!value) return MsgState::Error;
        switch (value.unwrap()) {
            case 0: return MsgState::All;
            case 1: return MsgState::FriendsOnly;
            default: return MsgState::Off;
        }
    }
    return MsgState::Error;
}

class MsgStateFetcher : public CCObject {
public:
    static MsgStateFetcher* get() {
        // Lebt für die gesamte Spielsitzung (Referenzzähler 1, wird nie freigegeben).
        static MsgStateFetcher* instance = new MsgStateFetcher();
        return instance;
    }

    MsgState stateFor(int accountID) const {
        auto it = m_states.find(accountID);
        return it == m_states.end() ? MsgState::Unknown : it->second;
    }

    void request(int accountID) {
        if (accountID <= 0) return;
        auto state = this->stateFor(accountID);
        if (state != MsgState::Unknown && state != MsgState::Error) return;

        m_states[accountID] = MsgState::Pending;
        // Neueste Anfragen zuerst: was gerade auf dem Bildschirm ist, kommt vorne dran.
        m_queue.push_front(accountID);
        this->pump();
    }

private:
    std::unordered_map<int, MsgState> m_states;
    std::deque<int> m_queue;
    async::TaskHolder<web::WebResponse> m_task;
    bool m_busy = false;
    int m_current = 0;
    int m_failStreak = 0;

    void pump() {
        if (m_busy || m_queue.empty()) return;
        m_busy = true;

        m_current = m_queue.front();
        m_queue.pop_front();

        web::WebRequest req;
        // Die GD-Server lehnen Anfragen mit fremdem User-Agent ab.
        req.userAgent("");
        req.header("Content-Type", "application/x-www-form-urlencoded");
        req.bodyString(fmt::format("targetAccountID={}&secret={}", m_current, GD_SECRET));
        req.timeout(asp::Duration::fromSecs(10));

        m_task.spawn(
            "Message Glow: user info",
            req.post(USER_INFO_URL),
            [this](web::WebResponse res) { this->onResponse(std::move(res)); }
        );
    }

    void onResponse(web::WebResponse res) {
        auto state = MsgState::Error;
        if (res.ok()) {
            state = parseUserInfo(res.string().unwrapOr(""));
        }
        else {
            log::warn("getGJUserInfo20 für Account {} fehlgeschlagen (HTTP {})", m_current, res.code());
        }

        m_states[m_current] = state;
        m_failStreak = state == MsgState::Error ? std::min(m_failStreak + 1, 5) : 0;

        // Pause bis zur nächsten Anfrage; bei Fehlern (z. B. Rate-Limit) exponentiell länger warten.
        float delay = static_cast<float>(Mod::get()->getSettingValue<double>("request-delay"));
        delay *= static_cast<float>(1 << m_failStreak);

        CCScheduler::get()->scheduleSelector(
            schedule_selector(MsgStateFetcher::onCooldownDone), this, 0.f, 0, delay, false
        );
    }

    void onCooldownDone(float) {
        m_busy = false;
        this->pump();
    }
};

CCLabelBMFont* findCreatorLabelIn(CCNode* node, std::string const& creatorName, int depth = 0) {
    if (!node || depth > 4) return nullptr;
    auto children = node->getChildren();
    if (!children) return nullptr;

    for (auto child : CCArrayExt<CCNode*>(children)) {
        if (auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(child)) {
            if (auto label = typeinfo_cast<CCLabelBMFont*>(btn->getNormalImage())) {
                std::string_view text = label->getString();
                if (text.find(creatorName) != std::string_view::npos) {
                    return label;
                }
            }
            continue;
        }
        if (typeinfo_cast<CCLabelBMFont*>(child)) continue;
        if (auto found = findCreatorLabelIn(child, creatorName, depth + 1)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

class $modify(MsgGlowLevelCell, LevelCell) {
    struct Fields {
        int m_accountID = 0;
    };

    void loadCustomLevelCell() {
        LevelCell::loadCustomLevelCell();

        this->unschedule(schedule_selector(MsgGlowLevelCell::pollMsgState));
        this->clearIndicator();

        if (!Mod::get()->getSettingValue<bool>("enabled") || !m_level) return;

        int accountID = m_level->m_accountID.value();
        m_fields->m_accountID = accountID;
        // Account-ID 0 = nicht registrierter Spieler, der kann eh keine Nachrichten empfangen.
        if (accountID <= 0) return;

        MsgStateFetcher::get()->request(accountID);
        if (!this->tryApplyState()) {
            this->schedule(schedule_selector(MsgGlowLevelCell::pollMsgState), 0.2f);
        }
    }

    void pollMsgState(float) {
        if (this->tryApplyState()) {
            this->unschedule(schedule_selector(MsgGlowLevelCell::pollMsgState));
        }
    }

    // true = fertig (egal ob markiert oder nicht), false = Ergebnis steht noch aus
    bool tryApplyState() {
        switch (MsgStateFetcher::get()->stateFor(m_fields->m_accountID)) {
            case MsgState::Unknown:
            case MsgState::Pending:
                return false;
            case MsgState::All:
                this->applyIndicator(Mod::get()->getSettingValue<ccColor3B>("glow-color"));
                return true;
            case MsgState::FriendsOnly:
                if (Mod::get()->getSettingValue<bool>("show-friends-only")) {
                    this->applyIndicator(Mod::get()->getSettingValue<ccColor3B>("friends-color"));
                }
                return true;
            default:
                return true;
        }
    }

    CCLabelBMFont* findCreatorLabel() {
        if (!m_mainLayer) return nullptr;

        // Mit installiertem node-ids-Mod hat der Button eine feste ID.
        if (auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(m_mainLayer->getChildByIDRecursive("creator-name"))) {
            if (auto label = typeinfo_cast<CCLabelBMFont*>(btn->getNormalImage())) {
                return label;
            }
        }

        // Fallback: den Button suchen, dessen Text den Creator-Namen enthält ("By Name").
        std::string creatorName = m_level ? std::string(m_level->m_creatorName) : "";
        if (creatorName.empty()) return nullptr;
        return findCreatorLabelIn(m_mainLayer, creatorName);
    }

    void clearIndicator() {
        auto label = this->findCreatorLabel();
        if (!label) return;
        if (auto parent = label->getParent()) {
            if (auto glow = parent->getChildByID("glow"_spr)) glow->removeFromParent();
            if (auto icon = parent->getChildByID("mail-icon"_spr)) icon->removeFromParent();
        }
        label->setColor({255, 255, 255});
    }

    void applyIndicator(ccColor3B color) {
        auto label = this->findCreatorLabel();
        if (!label) return;
        auto parent = label->getParent();
        if (!parent) return;

        this->clearIndicator();
        label->setColor(color);

        // "Leuchten": eine additiv geblendete Kopie des Namens über dem Original.
        // (Kann nicht direkt Kind des Labels sein, weil CCLabelBMFont ein SpriteBatchNode ist.)
        auto glow = CCLabelBMFont::create(label->getString(), label->getFntFile());
        if (glow) {
            glow->setID("glow"_spr);
            glow->setAnchorPoint(label->getAnchorPoint());
            glow->setPosition(label->getPosition());
            glow->setScale(label->getScale());
            glow->setColor(color);
            glow->setBlendFunc({GL_SRC_ALPHA, GL_ONE});
            glow->setOpacity(120);
            parent->addChild(glow, label->getZOrder() + 1);

            if (Mod::get()->getSettingValue<bool>("pulse")) {
                glow->runAction(CCRepeatForever::create(CCSequence::create(
                    CCEaseSineInOut::create(CCFadeTo::create(0.9f, 200)),
                    CCEaseSineInOut::create(CCFadeTo::create(0.9f, 30)),
                    nullptr
                )));
            }
        }

        if (Mod::get()->getSettingValue<bool>("show-icon")) {
            if (auto icon = CCSprite::createWithSpriteFrameName("accountBtn_messages_001.png")) {
                icon->setID("mail-icon"_spr);
                auto labelSize = label->getScaledContentSize();
                float targetHeight = labelSize.height * 0.9f;
                float iconHeight = icon->getContentSize().height;
                if (iconHeight > 0.f) {
                    icon->setScale(targetHeight / iconHeight);
                }
                float rightEdge = label->getPositionX()
                    + (1.f - label->getAnchorPoint().x) * labelSize.width;
                float centerY = label->getPositionY()
                    + (0.5f - label->getAnchorPoint().y) * labelSize.height;
                icon->setAnchorPoint({0.f, 0.5f});
                icon->setPosition({rightEdge + 3.f, centerY});
                icon->setColor(color);
                parent->addChild(icon, label->getZOrder() + 1);
            }
        }
    }
};
