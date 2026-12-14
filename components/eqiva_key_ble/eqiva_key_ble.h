#pragma once

#include "esphome/components/esp32_ble_client/ble_client_base.h"
#include "esphome/components/esp32_ble_tracker/esp32_ble_tracker.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"
#include "esphome/core/automation.h"
#include "esphome/core/defines.h"

#include <ctime>
#include <deque>
#include <queue>
#include "eQ3_constants.h"
#include "eQ3_message.h"
#include "eQ3_util.h"
#include "eQ3_admin.h"
#include "eQ3_card.h"
#include <esp_log.h>

#ifdef USE_ESP32


namespace esphome {
namespace eqiva_key_ble {


using namespace esp32_ble_client;

class EqivaKeyBle;

class EqivaKeyBle : public BLEClientBase {
    bool sendMessage(eQ3Message::Message *msg, bool nonce);
    void retainMessage(eQ3Message::Message *msg);
    void sendFragment();
    void sendNonce();
    void init();
    void finishPair();
    void resetSession();
    void watchdog();
    void handleWriteFailure(int err);
    void ecoRequestConnect();
    void applyBalancedParams();
    void requestStatus();
    // Read requests (status, user list, auto-relock program, mount options, user program, log page) never replace a pending message.
    static bool isReadRequest(char id) {
        return id == (char) 0x82 || id == (char) 0x8B || id == (char) 0x95 || id == (char) 0x84 || id == (char) 0x92 ||
               id == (char) 0x98;
    }

    // All text sensors are optional in the YAML schema, so every publish must be null-safe.
    static void publish(text_sensor::TextSensor *sensor, const std::string &value) {
        if (sensor != nullptr)
            sensor->publish_state(value);
    }
    static void publishIfChanged(text_sensor::TextSensor *sensor, const std::string &value) {
        if (sensor != nullptr && sensor->state != value)
            sensor->publish_state(value);
    }

    std::queue<eQ3Message::MessageFragment> sendQueue;
    BLECharacteristic *write{nullptr};
    BLECharacteristic *read{nullptr};
    bool sendingNonce{false};
    // All times in ms from millis(); unsigned subtraction is wraparound-safe.
    static constexpr uint32_t WATCHDOG_INTERVAL_MS = 500;
    static constexpr uint32_t SEND_TIMEOUT_MS = 3000;    // nonce answer / write ack
    static constexpr uint8_t MAX_NONCE_RETRIES = 3;      // resends after the first request
    static constexpr uint8_t MAX_WRITE_FAILURES = 3;
    uint32_t sending{0};        // millis() of the fragment write in flight, 0 = none
    uint32_t nonceSentAt{0};
    uint8_t nonceRetries{0};
    uint8_t writeFailures{0};
    uint32_t pendingSince{0};       // millis() when currentMsg was retained
    uint32_t commandTimeout{20000}; // pending open/unlock expire after this
    static bool isExpiringCommand(eQ3Message::Message *msg);
    bool dropExpiredPending(uint32_t now);
    // Power modes. All state is per instance: several locks may use different modes.
    static constexpr uint8_t POWER_FAST = 0;
    static constexpr uint8_t POWER_BALANCED = 1;
    static constexpr uint8_t POWER_ECO = 2;
    static constexpr uint32_t BALANCED_SETTLE_MS = 1000;  // idle session before the param update
    static constexpr uint32_t BALANCED_CHECK_MS = 2000;   // read back the params this long after the request
    static constexpr uint32_t MOVING_HOLD_MS = 30000;     // keep the link while the lock reports MOVING
    uint8_t powerMode{POWER_FAST};
    bool ecoConnectRequested{false};  // one promotion per pending need; auto_connect is the fallback
    bool connParamsApplied{false};    // Balanced: update sent on this link
    bool connParamsChecked{false};    // Balanced: read-back logged on this link
    bool reconnectForDefaults{false}; // Fast after Balanced: reconnect once idle (stack defaults)
    bool lockMoving{false};           // last status answer was MOVING
    uint16_t balancedInterval{80};    // 1.25 ms units (80 = 100 ms)
    uint32_t idleTimeout{10000};
    uint32_t ecoStatusInterval{3600000};
    uint32_t lastActivity{0};
    uint32_t lastStatusAt{0};
    uint32_t statusJitter{0};         // Eco: random delay (< 60 s) of the next status poll
    uint32_t connParamsAt{0};
    uint32_t movingSince{0};
    // Incoming multi-fragment frames (app c1/c.java) and fragment acks in both directions.
    static constexpr size_t RX_MAX_FRAME = 256;     // type byte + data
    static constexpr uint32_t RX_TIMEOUT_MS = 5000; // drop an incomplete frame after this
    std::string rxBuffer;            // frame being reassembled: type byte + data
    int rxRemaining{-1};             // fragments still expected, -1 = no frame in progress
    uint32_t rxSince{0};
    bool ackPending{false};          // FRAGMENT_ACK to send for an incoming fragment
    char ackStatus{0};
    bool awaitingAck{false};         // waiting for the lock's ack of our last fragment
    char awaitingAckStatus{0};       // status byte of that fragment (the ack echoes it)
    uint32_t awaitingAckSince{0};
    // Lock clock: the lock sets it from every status request.
    static constexpr uint32_t CLOCK_WAIT_MS = 30000;      // after boot
    static constexpr time_t MIN_VALID_TIME = 1704067200;  // 2024-01-01
    bool statusDeferred{false};
    bool clockWaitOver{false};
    bool clockWarned{false};
    bool statusSentWithoutTime{false};  // correct the lock clock once the time becomes valid
    int8_t ownRights{-1};            // own user rights from the last status, -1 = unknown
#ifdef USE_EQIVA_KEY_BLE_ADMIN
    static constexpr uint8_t REFRESH_USERS = 1;
    static constexpr uint8_t REFRESH_PROGRAM = 2;
    static constexpr uint8_t REFRESH_STATUS = 4;
    static constexpr uint8_t REFRESH_MOUNT = 8;
    static constexpr uint8_t REFRESH_USER_PROGRAM = 16;
    static constexpr uint32_t ADMIN_REFRESH_DELAY_MS = 2000;
    eq3admin::UserEntry users[eq3admin::MAX_USERS];
    uint8_t refreshDue{0};        // REFRESH_* bits, handled one at a time by watchdog()
    uint32_t refreshSince{0};
    bool adminRefreshDue{true};   // first status answer after boot loads the admin sensors
    bool adminAllowed(const char *what);
    bool checkUser(int user, const char *what);
    void sendAdmin(eQ3Message::Message *msg);
    void applyUserRecord(uint8_t header, const std::string &raw);
    void publishUserList();
    void scheduleRefresh(uint8_t what);
    void runRefresh();
    // User program writes (0x94): one per group of identical days, sent one at a time by watchdog().
    static constexpr uint32_t PROGRAM_WRITE_MIN_MS = 500;       // between two writes
    static constexpr uint32_t PROGRAM_ANSWER_TIMEOUT_MS = 3000; // next write without an answer after this
    static constexpr uint32_t PROGRAM_QUEUE_TIMEOUT_MS = 60000; // unsent rest dropped after this
    std::deque<std::string> programWrites;
    int8_t programWriteUser{-1};
    uint32_t programQueuedAt{0};
    uint32_t programSentAt{0};
    bool programAwaitingAnswer{false};
    uint8_t programReadMask{0};   // users whose program read is pending (bit n = user n), read one at a time
    void sendNextProgramWrite(uint32_t now);
    // Lock log (0x98/0x99): read page by page like the app, then page 0 again - if it changed, an entry
    // was written during the read (the pages shift) and the read starts again. New entries = difference
    // to the last complete read.
    static constexpr uint8_t REFRESH_LOG = 32;
    static constexpr uint32_t LOG_PAGE_RETRY_MS = 4000;     // page request repeated without an answer
    static constexpr uint8_t LOG_PAGE_RETRIES = 2;
    static constexpr uint8_t LOG_MAX_RESTARTS = 3;          // after a failed consistency check
    static constexpr uint32_t LOG_READ_TIMEOUT_MS = 90000;  // read dropped after this long without a page
    int8_t logPage{-1};              // page being read, -1 = no read running
    bool logVerifying{false};        // logPage 0 is the consistency check after the last page
    bool logPageSent{false};         // request for logPage sent, its answer not received yet
    bool logPageAsked{false};        // a request for logPage went out in this read (a late answer still counts)
    uint32_t logPageSentAt{0};
    uint8_t logPageRetries{0};
    uint8_t logRestarts{0};
    uint8_t logFirstPageCount{0};    // entries of the read's first page 0 (compared by the check)
    uint32_t logActivityAt{0};       // start of the read or last page received
    bool logPublishPages{false};     // publish the pages when this read is complete (request_log)
    bool logReadAgain{false};        // another read was asked for while this one ran
    bool logReadAgainPublish{false};
    bool logBaseline{false};         // logKnown holds a complete read
    bool logKnownNewestFirst{false}; // order of logKnown (the quick check needs newest first)
    bool logUserNames{false};        // last_log_entry / on_log_entry configured: read the user names at connect
    int8_t logPublishNext{-1};       // next lock_log page to publish (one per watchdog tick), -1 = none
    std::vector<eq3admin::LogEntry> logRead;   // entries of the running read
    std::vector<eq3admin::LogEntry> logKnown;  // entries of the last complete read
    CallbackManager<void(int, std::string, std::string, std::string, std::string, std::string)> logEntryCallback;
    void startLogRead(bool publishPages, bool sendNow);
    void sendLogPage();
    void handleLogPage(const std::string &payload);
    void finishLogRead();
    void dropLogRead(const char *why);
    void publishNextLogPage();
#endif
    // on_pair_success: user id, user key (32 hex), lock MAC - once per confirmed pairing.
    CallbackManager<void(int, std::string, std::string)> pairSuccessCallback;
    eQ3Message::Message *currentMsg{nullptr};
    bool requestPair{false};

    std::string getClientState() {
        std::string client_state;
        switch(this->state()) {
            case espbt::ClientState::INIT: {
                client_state = "INIT";
                break;
            }
            case espbt::ClientState::DISCONNECTING: {
                client_state = "DISCONNECTING";
                break;
            }
            case espbt::ClientState::IDLE: {
                client_state = "IDLE";
                break;
            }
            case espbt::ClientState::DISCOVERED: {
                client_state = "DISCOVERED";
                break;
            }
            case espbt::ClientState::CONNECTING: {
                client_state = "CONNECTING";
                break;
            }
            case espbt::ClientState::CONNECTED: {
                client_state = "CONNECTED";
                break;
            }
            case espbt::ClientState::ESTABLISHED: {
                client_state = "ESTABLISHED";
                break;
            }
        }
        return client_state;
    }
    public:
        ClientState clientState;
        void startPair();
        // A connect ends an unfinished pairing: otherwise its card key would make the next validated
        // message count as a pairing (on_pair_success) or a pending request would go to the new lock.
        void cancelPair() {
            clientState.card_key.clear();
            requestPair = false;
        }
        void applySettings();
        void sendCommand(CommandType command);
        // Another lock or user (connect/pair): cached lock data no longer applies.
        void identityChanged();
        void set_user_id(int user_id) {
            clientState.user_id = user_id;
        }
        void set_command_timeout(uint32_t command_timeout) { commandTimeout = command_timeout; }
        // Power mode: 0 = fast (default, unchanged behaviour), 1 = balanced, 2 = eco.
        // Safe to call before setup() and at runtime, e.g. from a template select:
        //   on_value: - lambda: 'id(key_ble).set_power_mode(i);'
        void set_power_mode(uint8_t mode);
        void set_balanced_interval(uint32_t ms) {
            uint32_t units = ms * 4 / 5;  // 1.25 ms units
            balancedInterval = (uint16_t) (units < 8 ? 8 : (units > 400 ? 400 : units));  // 10-500 ms
        }
        void set_idle_timeout(uint32_t ms) { idleTimeout = ms < 5000 ? 5000 : ms; }
        void set_eco_status_interval(uint32_t ms) { ecoStatusInterval = (ms != 0 && ms < 60000) ? 60000 : ms; }
        void set_user_key(std::string user_key) {
            if (user_key.length() > 0) {
                clientState.user_key = hexstring_to_string(user_key);
            }
        }
        void set_card_key(std::string card_key) {
            if (card_key.length() == 0) {
                return;
            }
            // The QR code content holds the 32 hex chars of the card key at offset 14.
            if (card_key.length() < 46) {
                ESP_LOGE("eqiva_key_ble", "Card key too short (%u chars), enter the complete QR code content", (unsigned) card_key.length());
                clientState.card_key.clear();
                return;
            }
            for(char &c : card_key)
                c = tolower(c);
            clientState.card_key = card_key.substr(14, 32);
        }
        void set_turn_left(bool turn_left) { clientState.turn_left = turn_left; }
        void set_key_horizontal(bool key_horizontal) { clientState.key_horizontal = key_horizontal; }
        void set_lock_turns(int lock_turns) { clientState.lock_turns = lock_turns; }


        void set_lock_ble_state_sensor(text_sensor::TextSensor *lock_ble_state_sensor) { this->lock_ble_state_sensor_ = lock_ble_state_sensor; }
        void set_low_battery_sensor(text_sensor::TextSensor *low_battery_sensor) { this->low_battery_sensor_ = low_battery_sensor; }
        void set_lock_status_sensor(text_sensor::TextSensor *lock_status_sensor) { this->lock_status_sensor_ = lock_status_sensor; }
        void set_user_key_sensor(text_sensor::TextSensor *user_key_sensor) { this->user_key_sensor_ = user_key_sensor; }
        void set_user_id_sensor(text_sensor::TextSensor *user_id_sensor) { this->user_id_sensor_ = user_id_sensor; }
        void set_mac_address_sensor(text_sensor::TextSensor *mac_address_sensor) { this->mac_address_sensor_ = mac_address_sensor; }
        void set_user_rights_sensor(text_sensor::TextSensor *user_rights_sensor) { this->user_rights_sensor_ = user_rights_sensor; }
        void set_auto_relock_mode_sensor(text_sensor::TextSensor *auto_relock_mode_sensor) { this->auto_relock_mode_sensor_ = auto_relock_mode_sensor; }
#ifdef USE_EQIVA_KEY_BLE_ADMIN
        void requestUserList();
        void setUserName(int user, const std::string &name);
        void setUserRights(int user, const std::string &rights);
        void removeUser(int user);
        void setAutoRelockMode(const std::string &mode);
        void requestAutoRelockProgram();
        void setAutoRelockProgram(const std::string &from, const std::string &until);
        void requestMountOptions();
        void requestUserProgram(int user);
        void setUserProgram(int user, const std::string &program);
        void set_mount_options_sensor(text_sensor::TextSensor *mount_options_sensor) { this->mount_options_sensor_ = mount_options_sensor; }
        void set_user_program_sensor(text_sensor::TextSensor *user_program_sensor) { this->user_program_sensor_ = user_program_sensor; }
        void set_user_list_sensor(text_sensor::TextSensor *user_list_sensor) { this->user_list_sensor_ = user_list_sensor; }
        void set_auto_relock_program_sensor(text_sensor::TextSensor *auto_relock_program_sensor) { this->auto_relock_program_sensor_ = auto_relock_program_sensor; }
        // Reads the log when asked (no automatic reads: poll from the YAML, e.g. interval:). Reports new
        // entries (last_log_entry, on_log_entry); publishPages also publishes all pages to lock_log.
        void requestLog(bool publishPages);
        void publishLog();
        void set_lock_log_sensor(text_sensor::TextSensor *lock_log_sensor) { this->lock_log_sensor_ = lock_log_sensor; }
        void set_last_log_entry_sensor(text_sensor::TextSensor *last_log_entry_sensor) {
          this->last_log_entry_sensor_ = last_log_entry_sensor;
          this->logUserNames = true;
        }
        template<typename F> void add_on_log_entry_callback(F &&callback) {
          this->logEntryCallback.add(std::forward<F>(callback));
          this->logUserNames = true;
        }
#endif

        template<typename F> void add_on_pair_success_callback(F &&callback) {
          this->pairSuccessCallback.add(std::forward<F>(callback));
        }

        void set_state(esphome::esp32_ble_tracker::ClientState st) {
            BLEClientBase::set_state(st);
            // The link is gone, also when BLEClientBase tears it down without CLOSE_EVT
            // (DISCONNECTING timeout, BLE disable): the characteristic pointers are freed and
            // no session state may survive into the next connection.
            if (st == espbt::ClientState::IDLE || st == espbt::ClientState::INIT) {
                resetSession();
            }
            publishIfChanged(this->lock_ble_state_sensor_, getClientState());
        };
        void setup() override;
        void dump_config() override;
        bool gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                                esp_ble_gattc_cb_param_t *param) override;

    protected: 
        text_sensor::TextSensor *lock_ble_state_sensor_{nullptr};                
        text_sensor::TextSensor *low_battery_sensor_{nullptr};
        text_sensor::TextSensor *lock_status_sensor_{nullptr};
        text_sensor::TextSensor *user_key_sensor_{nullptr};
        text_sensor::TextSensor *user_id_sensor_{nullptr};
        text_sensor::TextSensor *mac_address_sensor_{nullptr};
        text_sensor::TextSensor *user_rights_sensor_{nullptr};
        text_sensor::TextSensor *auto_relock_mode_sensor_{nullptr};
#ifdef USE_EQIVA_KEY_BLE_ADMIN
        text_sensor::TextSensor *user_list_sensor_{nullptr};
        text_sensor::TextSensor *auto_relock_program_sensor_{nullptr};
        text_sensor::TextSensor *mount_options_sensor_{nullptr};
        text_sensor::TextSensor *user_program_sensor_{nullptr};
        text_sensor::TextSensor *lock_log_sensor_{nullptr};
        text_sensor::TextSensor *last_log_entry_sensor_{nullptr};
#endif

};


template<typename... Ts>
class EqivaSettings : public Action<Ts...>, public Parented<EqivaKeyBle> {
    TEMPLATABLE_VALUE(bool, turn_left)
    TEMPLATABLE_VALUE(bool, key_horizontal)
    TEMPLATABLE_VALUE(int, lock_turns)
    public:
        void play(const Ts &...x) override { 
            auto turn_left = this->turn_left_.value(x...);
            auto key_horizontal = this->key_horizontal_.value(x...);
            auto lock_turns = this->lock_turns_.value(x...);
            this->parent_->set_turn_left(turn_left);
            this->parent_->set_key_horizontal(key_horizontal);
            this->parent_->set_lock_turns(lock_turns);
            this->parent_->applySettings();
        }
};

template<typename... Ts>
class EqivaConnect : public Action<Ts...>, public Parented<EqivaKeyBle> {
    TEMPLATABLE_VALUE(std::string, mac_address)
    TEMPLATABLE_VALUE(int, user_id)
    TEMPLATABLE_VALUE(std::string, user_key)
    public:
        void play(const Ts &...x) override {
            this->parent_->cancelPair();
            auto mac_address = this->mac_address_.value(x...);
            auto current_mac_address = this->parent_->get_address();
            auto user_id = this->user_id_.value(x...);
            // Only a switch away from a lock that was already set counts (0 = not set yet at boot,
            // 1 = parked by the disconnect action): a message pending since boot must survive.
            const bool changed = current_mac_address > 1 &&
                                 (string_to_mac(mac_address) != current_mac_address ||
                                  user_id != (uint8_t) this->parent_->clientState.user_id);
            if (current_mac_address != 0 && (string_to_mac(mac_address) < current_mac_address || string_to_mac(mac_address) > current_mac_address)) {
                this->parent_->disconnect();
            }
            if (changed) {
                this->parent_->identityChanged();
            }
            auto user_key = this->user_key_.value(x...);
            this->parent_->set_user_id(user_id);
            this->parent_->set_user_key(user_key);
            this->parent_->set_address(string_to_mac(mac_address));
            this->parent_->connect();
            ESP_LOGD("ESP Eqiva", " Address: %s, %s", this->parent_->address_str(), mac_address.c_str());

        }
};

template<typename... Ts>
class EqivaDisconnect : public Action<Ts...>, public Parented<EqivaKeyBle> {
    public:
        void play(const Ts &...x) {
            // this->parent_->set_user_id(255);
            // this->parent_->set_user_key("");
            this->parent_->disconnect();
            this->parent_->set_address(1);
        }
};

template<typename... Ts>
class EqivaPair : public Action<Ts...>, public Parented<EqivaKeyBle> {
    TEMPLATABLE_VALUE(std::string, card_key)
    TEMPLATABLE_VALUE(std::string, mac_address)
    public:
        void play(const Ts &...x) {
            // MAC and key from one trimmed card text (QR code content M<12 hex MAC>K<32 hex key>...).
            const std::string card = eq3card::trim(this->card_key_.value(x...));
            uint64_t new_mac = eq3card::cardMac(card);
            if (this->mac_address_.has_value()) {   // deprecated option
                const uint64_t given = string_to_mac(this->mac_address_.value(x...));
                if (new_mac == 0) {
                    new_mac = given;                 // no MAC in the card text: old behaviour
                } else if (given != 0 && given != new_mac) {
                    ESP_LOGW("eqiva_key_ble", "Pair: the deprecated mac_address differs from the MAC in the card key, using the card's");
                }
            }
            if (new_mac == 0) {
                ESP_LOGE("eqiva_key_ble", "Pair: no lock MAC in the card key (expected the QR code content "
                                          "M<12 hex>K<32 hex>...), pairing not started");
                return;
            }
            ESP_LOGI("eqiva_key_ble", "Pairing with lock %s", eq3card::cardMacText(new_mac).c_str());
            // Switch to the new lock before pairing; otherwise the nonce and the pairing
            // request would go to the lock that is currently connected.
            const uint64_t cur_mac = this->parent_->get_address();
            if (cur_mac > 1 && new_mac != cur_mac) {
                ESP_LOGW("eqiva_key_ble", "Pairing with a different lock (%s instead of %s), disconnecting the current one",
                         eq3card::cardMacText(new_mac).c_str(), eq3card::cardMacText(cur_mac).c_str());
                this->parent_->disconnect();
            }
            this->parent_->identityChanged();  // pairing always yields a new user
            this->parent_->set_address(new_mac);
            this->parent_->set_card_key(card);
            this->parent_->startPair();
        }
};

template<typename... Ts>
class EqivaLock : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) { this->parent_->sendCommand(LOCK); }
};

template<typename... Ts>
class EqivaUnlock : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) { this->parent_->sendCommand(UNLOCK); }
};

template<typename... Ts>
class EqivaOpen : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) { this->parent_->sendCommand(OPEN); }
};

template<typename... Ts>
class EqivaStatus : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) { this->parent_->sendCommand(REQUEST_STATUS); }
};

#ifdef USE_EQIVA_KEY_BLE_ADMIN
template<typename... Ts>
class EqivaRequestUserList : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) override { this->parent_->requestUserList(); }
};

template<typename... Ts>
class EqivaSetUserName : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(int, user_id)
  TEMPLATABLE_VALUE(std::string, name)
 public:
  void play(const Ts &...x) override { this->parent_->setUserName(this->user_id_.value(x...), this->name_.value(x...)); }
};

template<typename... Ts>
class EqivaSetUserRights : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(int, user_id)
  TEMPLATABLE_VALUE(std::string, rights)
 public:
  void play(const Ts &...x) override { this->parent_->setUserRights(this->user_id_.value(x...), this->rights_.value(x...)); }
};

template<typename... Ts>
class EqivaRemoveUser : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(int, user_id)
 public:
  void play(const Ts &...x) override { this->parent_->removeUser(this->user_id_.value(x...)); }
};

template<typename... Ts>
class EqivaSetAutoRelockMode : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(std::string, mode)
 public:
  void play(const Ts &...x) override { this->parent_->setAutoRelockMode(this->mode_.value(x...)); }
};

template<typename... Ts>
class EqivaRequestAutoRelockProgram : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) override { this->parent_->requestAutoRelockProgram(); }
};

template<typename... Ts>
class EqivaSetAutoRelockProgram : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(std::string, from)
  TEMPLATABLE_VALUE(std::string, until)
 public:
  void play(const Ts &...x) override { this->parent_->setAutoRelockProgram(this->from_.value(x...), this->until_.value(x...)); }
};

template<typename... Ts>
class EqivaRequestMountOptions : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) override { this->parent_->requestMountOptions(); }
};

template<typename... Ts>
class EqivaRequestUserProgram : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(int, user_id)
 public:
  void play(const Ts &...x) override { this->parent_->requestUserProgram(this->user_id_.value(x...)); }
};

template<typename... Ts>
class EqivaSetUserProgram : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(int, user_id)
  TEMPLATABLE_VALUE(std::string, program)
 public:
  void play(const Ts &...x) override { this->parent_->setUserProgram(this->user_id_.value(x...), this->program_.value(x...)); }
};

template<typename... Ts>
class EqivaRequestLog : public Action<Ts...>, public Parented<EqivaKeyBle> {
  TEMPLATABLE_VALUE(bool, publish)
 public:
  void play(const Ts &...x) override { this->parent_->requestLog(this->publish_.value(x...)); }
};

template<typename... Ts>
class EqivaPublishLog : public Action<Ts...>, public Parented<EqivaKeyBle> {
 public:
  void play(const Ts &...x) override { this->parent_->publishLog(); }
};
#endif



}  // namespace eqiva_key_ble
}  // namespace esphome

#endif
