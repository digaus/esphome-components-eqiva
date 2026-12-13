#include "eqiva_key_ble.h"
#include "esphome/core/log.h"
#include <algorithm>
#include <cinttypes>
#include "eQ3_util.h"
#include "eQ3_message.h"
#include <sstream>
#include "esp_random.h"
#include <cstring>
#include <ctime>
#include <esp_gap_ble_api.h>

#ifdef USE_ESP32

namespace esphome {
namespace eqiva_key_ble {


static const char *const TAG = "eqiva_key_ble";
static const char *const RIGHTS_NAMES[] = {"BLOCKED", "TIMED", "PERMANENT", "ADMIN"};
static const char *const RELOCK_MODE_NAMES[] = {"NORMAL", "ALWAYS", "PROGRAM"};

void EqivaKeyBle::dump_config() {
  ESP_LOGCONFIG(TAG, "Eqiva Key-BLE:");
  ESP_LOGCONFIG(TAG, "  Address: %s", this->address_str());
  // Keys are secrets: only report whether they are set.
  ESP_LOGCONFIG(TAG, "  UserKey: %s", clientState.user_key.length() == 16 ? "set" : "missing/invalid");
  ESP_LOGCONFIG(TAG, "  UserId: %d", clientState.user_id);
  if (commandTimeout == 0) {
    ESP_LOGCONFIG(TAG, "  Command timeout (open/unlock): disabled");
  } else {
    ESP_LOGCONFIG(TAG, "  Command timeout (open/unlock): %u ms", (unsigned) commandTimeout);
  }
  static const char *const MODES[] = {"fast", "balanced", "eco"};
  ESP_LOGCONFIG(TAG, "  Power mode: %s", MODES[powerMode]);
  if (powerMode == POWER_BALANCED) {
    ESP_LOGCONFIG(TAG, "  Balanced interval: %u ms", (unsigned) (balancedInterval * 5 / 4));
  }
  if (powerMode == POWER_ECO) {
    ESP_LOGCONFIG(TAG, "  Idle timeout: %u ms, status interval: %u ms", (unsigned) idleTimeout,
                  (unsigned) ecoStatusInterval);
    if (commandTimeout != 0 && commandTimeout < 10000) {
      ESP_LOGW(TAG, "  command_timeout < 10 s with power_mode eco: open/unlock may expire while connecting");
    }
  }
  ESP_LOGCONFIG(TAG, "  CardKey: %s", clientState.card_key.length() > 0 ? "set" : "not set");
#ifdef USE_EQIVA_KEY_BLE_ADMIN
  ESP_LOGCONFIG(TAG, "  Administration: enabled");
#endif

}

void EqivaKeyBle::setup() {
  BLEClientBase::setup();
  lastActivity = millis();
  // Eco: first status poll within a minute after boot (also without a connect action),
  // spread over several locks by the random delay.
  lastStatusAt = millis() - ecoStatusInterval;
  statusJitter = esp_random() % 60000;
  // Runs via the scheduler, i.e. also while BLEClientBase has disabled its loop() (idle).
  this->set_interval("eqiva_watchdog", WATCHDOG_INTERVAL_MS, [this]() { this->watchdog(); });
}

void EqivaKeyBle::resetSession() {
  while (!this->sendQueue.empty()) {
    this->sendQueue.pop();
  }
  this->sending = 0;
  this->nonceRetries = 0;
  this->writeFailures = 0;
  this->connParamsApplied = false;
  this->connParamsChecked = false;
  this->reconnectForDefaults = false;  // a new link starts with the stack defaults anyway
  this->lockMoving = false;
  this->sendingNonce = false;
  this->rxBuffer.clear();
  this->rxRemaining = -1;
  this->ackPending = false;
  this->awaitingAck = false;
  this->clientState.remote_session_nonce.clear();
  this->clientState.local_session_nonce.clear();
  // BLEClientBase releases the services on disconnect, the characteristic pointers become invalid.
  this->write = nullptr;
  this->read = nullptr;
#ifdef USE_EQIVA_KEY_BLE_ADMIN
  // A sent page request or its answer may be lost with the link: ask again (runRefresh) once it is back.
  // A request still retained for the reconnect is sent then anyway.
  if (logPage >= 0 && logPageSent && !(currentMsg != nullptr && currentMsg->id == (char) 0x98)) {
    logPageSent = false;
    scheduleRefresh(REFRESH_LOG);
  }
#endif
}

bool EqivaKeyBle::gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t esp_gattc_if,
                                    esp_ble_gattc_cb_param_t *param) {

  publishIfChanged(this->mac_address_sensor_, this->address_str());

  if (!BLEClientBase::gattc_event_handler(event, esp_gattc_if, param))
    return false;

  publishIfChanged(this->lock_ble_state_sensor_, getClientState());

  switch (event) {
    case ESP_GATTC_SEARCH_CMPL_EVT: {
      if (this->state() == espbt::ClientState::ESTABLISHED) {
        // New connection: start from a clean session even if the previous link was torn
        // down without CLOSE/DISCONNECT event (BLEClientBase safety timeout, BLE disable).
        resetSession();
        lastActivity = millis();
        write = this->get_characteristic(esp32_ble_tracker::ESPBTUUID::from_raw("58e06900-15d8-11e6-b737-0002a5d5c51b"), esp32_ble_tracker::ESPBTUUID::from_raw("3141dd40-15db-11e6-a24b-0002a5d5c51b"));
        read = this->get_characteristic(esp32_ble_tracker::ESPBTUUID::from_raw("58e06900-15d8-11e6-b737-0002a5d5c51b"), esp32_ble_tracker::ESPBTUUID::from_raw("359d4820-15db-11e6-82bd-0002a5d5c51b"));
        if (write == nullptr || read == nullptr) {
          ESP_LOGE(TAG, "Eqiva characteristics not found, reconnecting");
          write = nullptr;
          read = nullptr;
          this->disconnect();
          break;
        }
        esp_err_t errRc = ::esp_ble_gattc_register_for_notify(
          this->gattc_if_,
          this->remote_bda_,
          read->handle
        );
        if (errRc != ESP_OK) {
          // Without the notification registration no answers from the lock arrive.
          ESP_LOGW(TAG, "register_for_notify failed (%d), reconnecting", errRc);
          write = nullptr;
          read = nullptr;
          this->disconnect();
          break;
        }

        init();
        if (currentMsg == NULL && requestPair == false && clientState.user_key.length() > 0 && clientState.user_id < 255) {
          requestStatus();
        }
  
      }
      break;
    }
    case ESP_GATTC_DISCONNECT_EVT: {
      ESP_LOGD(TAG, "ESP_GATTC_DISCONNECT_EVT");
      resetSession();
      break;
    }
    case ESP_GATTC_CLOSE_EVT: {
      // On an active disconnect CLOSE arrives first. If the address was changed meanwhile
      // (connect/pair with another lock), BLEClientBase drops the later DISCONNECT_EVT
      // because it no longer matches remote_bda_, so the session must be reset here too.
      ESP_LOGD(TAG, "ESP_GATTC_CLOSE_EVT");
      resetSession();
      break;
    }
    case ESP_GATTC_SEARCH_RES_EVT: {
      ESP_LOGD(TAG, "ESP_GATTC_REG_FOR_NOTIFY_EVT");
      break;
    }
    case ESP_GATTC_WRITE_CHAR_EVT: {
      ESP_LOGD(TAG, "ESP_GATTC_WRITE_CHAR_EVT");
      if (param->write.status != ESP_GATT_OK) {
        sending = 0;
        handleWriteFailure(param->write.status);
        break;
      }
      if (sending != 0) {
        ESP_LOGI(TAG, "Send successful after %u ms", (unsigned) (millis() - sending));
      }
      writeFailures = 0;
      sending = 0;
      sendFragment();
      break;
    }
    case ESP_GATTC_WRITE_DESCR_EVT: {
      ESP_LOGD(TAG, "ESP_GATTC_WRITE_DESCR_EVT");
      break;
    }
    case ESP_GATTC_NOTIFY_EVT: {
      ESP_LOGD(TAG, "ESP_GATTC_NOTIFY_EVT");
      sending = 0;
      lastActivity = millis();
      if (param != NULL) {
        // A fragment needs at least the status byte and the type byte; shorter
        // payloads would make MessageFragment::getData() throw (substr out of range).
        if (param->notify.value_len < 2) {
          ESP_LOGW(TAG, "Ignoring notification with invalid length %u", (unsigned) param->notify.value_len);
          break;
        }

        eQ3Message::MessageFragment frag;
        frag.data = std::string((char *) param->notify.value, param->notify.value_len);
        const int remaining = frag.getRemainingFragmentCount();
        // Reassemble frames like the eqiva app: a first fragment (bit 7) starts a new frame,
        // every further fragment must count down by exactly one.
        if (frag.isFirst()) {
          rxBuffer = frag.getData();  // type byte + data
        } else if (rxRemaining <= 0 || remaining != rxRemaining - 1) {
          // Dropped without ack; the frame in progress is kept (app behaviour).
          ESP_LOGW(TAG, "Unexpected fragment (remaining %d, expected %d), dropped", remaining, rxRemaining - 1);
          sendFragment();
          break;
        } else {
          rxBuffer.append(frag.getData());  // further fragments carry data only
        }
        rxRemaining = remaining;
        rxSince = millis();
        if (rxBuffer.size() > RX_MAX_FRAME) {
          ESP_LOGW(TAG, "Incoming frame too long (%u bytes), dropped", (unsigned) rxBuffer.size());
          rxBuffer.clear();
          rxRemaining = -1;
          sendFragment();
          break;
        }
        if (remaining != 0) {
          // Every accepted fragment except the last one is acknowledged with its status byte.
          ESP_LOGD(TAG, "Fragment received, %d more expected", remaining);
          ackStatus = frag.getStatusByte();
          ackPending = true;
          sendFragment();
          break;
        }
        std::string msgdata = rxBuffer;
        rxBuffer.clear();
        rxRemaining = -1;
        const char msgtype = msgdata[0];
        if (eQ3Message::Message::isTypeSecure(msgtype)) {
          if (msgdata.length() < 7) {
            ESP_LOGW(TAG, "Malformed secure message: length %zu < 7", msgdata.length());
            sendFragment();  // `sending` was reset above, keep the send queue moving
            return true;
          }
          auto msg_security_counter = static_cast<uint16_t>(static_cast<uint8_t>(msgdata[msgdata.length() - 6]));
          msg_security_counter <<= 8;
          msg_security_counter += static_cast<uint8_t>(msgdata[msgdata.length() - 5]);
          if (msg_security_counter <= clientState.remote_security_counter) {
              ESP_LOGD(TAG,"Remote security counter missmatch");
              sendFragment();  // `sending` was reset above, keep the send queue moving
              return true;
          }
          clientState.remote_security_counter = msg_security_counter;
          string msg_auth_value = msgdata.substr(msgdata.length() - 4, 4);
          ESP_LOGD(TAG, "# Auth value: ");
          ESP_LOGD(TAG, string_to_hex(msg_auth_value).c_str());
          //std::string decrypted = crypt_data(msgdata.substr(0, msgdata.length() - 6), msgtype,
          std::string decrypted = crypt_data(msgdata.substr(1, msgdata.length() - 7), msgtype, clientState.local_session_nonce, clientState.remote_security_counter, clientState.user_key);
          ESP_LOGD(TAG, "# Crypted data: ");
          ESP_LOGD(TAG, string_to_hex(msgdata.substr(1, msgdata.length() - 7)).c_str());
          std::string computed_auth_value = compute_auth_value(decrypted, msgtype, clientState.local_session_nonce, clientState.remote_security_counter, clientState.user_key);
          if (msg_auth_value != computed_auth_value) {
              ESP_LOGE(TAG,"# Auth value mismatch");
              clientState.remote_session_nonce.clear();
              clientState.remote_security_counter = 0;
              return true;
          }
          if(clientState.card_key.length() > 0 && clientState.user_id != 255) {
            if (this->user_key_sensor_ != nullptr) {
              ESP_LOGI(TAG, "Pairing successfull, user_id: %d (user_key is shown in the user_key text sensor)", clientState.user_id);
            } else {
              // Without the text sensor the log is the only place to get the key from.
              ESP_LOGI(TAG, "Pairing successfull, please copy user_key: %s and user_id: %d into your yaml", string_to_hex(clientState.user_key).c_str(), clientState.user_id);
            }
            clientState.card_key.clear();
            publish(this->user_key_sensor_, string_to_hex(clientState.user_key));
            publish(this->user_id_sensor_, std::to_string((uint8_t) clientState.user_id));
          }
          msgdata = decrypted;
          ESP_LOGD(TAG, "# Decrypted: ");
          ESP_LOGD(TAG, string_to_hex(msgdata).c_str());

        }
#ifdef USE_EQIVA_KEY_BLE_ADMIN
        // Any answer frame lets the next program write go (the app waits for one); fragment acks and
        // 0x05 STATUS_CHANGED are no answers (the app does not count 0x05 either).
        if (msgtype != 0 && msgtype != (char) 0x05) {
          programAwaitingAnswer = false;
        }
#endif
        switch (msgtype) {
          case 0: {
              // FRAGMENT_ACK from the lock (msgdata = [0x00][acked status byte]): our next
              // fragment may follow (sendFragment() below). Only the ack of our last fragment counts.
              if (awaitingAck && msgdata.size() > 1 && (msgdata[1] & 0x7F) == (awaitingAckStatus & 0x7F)) {
                ESP_LOGD(TAG, "Fragment ack from the lock");
                awaitingAck = false;
              } else {
                ESP_LOGD(TAG, "Unexpected fragment ack from the lock, ignored");
              }
              break;
          }

          case 0x81: {  // answer with security: P0 = msgdata[0] (decrypted payload)
              if (!msgdata.empty() && (msgdata[0] & 0x80)) {
                ESP_LOGW(TAG, "Lock answered NOT OK (0x%02x): the last request was refused", (uint8_t) msgdata[0]);
              } else {
                ESP_LOGD(TAG, "Lock answered OK");
              }
              break;
          }

          case 0x01: {  // answer without security: P0 = msgdata[1] (msgdata[0] is the type)
              if (msgdata.size() > 1 && (msgdata[1] & 0x80)) {
                ESP_LOGW(TAG, "Lock answered NOT OK without session (0x%02x)", (uint8_t) msgdata[1]);
              } else {
                ESP_LOGD(TAG, "Lock answered OK without session");
              }
              break;
          }

          case 0x05: {
              ESP_LOGD(TAG, "Case 0x05");
              requestStatus();
              break;
          }

          case 0x03: {
              // Nonce success
              ESP_LOGD(TAG, "Case 0x03");
              if (msgdata.length() < 10) {
                ESP_LOGW(TAG, "Connection info message too short (len: %zu)", msgdata.length());
                break;
              }
              eQ3Message::Connection_Info_Message message;
              message.data = msgdata;
              clientState.user_id = message.getUserId();
              clientState.remote_session_nonce = message.getRemoteSessionNonce();
              clientState.local_security_counter = 1;
              clientState.remote_security_counter = 0;
              if (clientState.remote_session_nonce.length() == 8) {
                ESP_LOGD(TAG,"Nonce exchanged: %s",  string_to_hex(clientState.remote_session_nonce).c_str());
                ESP_LOGD(TAG,"Remote user_id: %d",  clientState.user_id);

              } else {
                ESP_LOGE(TAG,"error Nonce exchanged: %s",  string_to_hex(clientState.remote_session_nonce).c_str());
              }

              int user_id = message.getUserId();
              // While pairing (card key set) the key is not confirmed yet; it is published
              // when the first secure message validates with it (see pairing success above).
              if (clientState.card_key.empty()) {
                publish(this->user_key_sensor_, string_to_hex(clientState.user_key));
                publish(this->user_id_sensor_, std::to_string(user_id));
              }

              sendingNonce = false;
              nonceRetries = 0;
              if (requestPair) {
                // Pairing goes first: a pending message (e.g. a status poll) would otherwise
                // be sent instead and the pairing request would never go out.
                requestPair = false;
                if (currentMsg != nullptr) {
                  ESP_LOGD(TAG, "Dropping pending message 0x%02x for pairing", (uint8_t) currentMsg->id);
                  delete currentMsg;
                  currentMsg = nullptr;
                }
                if ((uint8_t) clientState.user_id == 255) {
                  ESP_LOGW(TAG, "Lock answered user_id 255: pairing will fail. Is the lock in pairing mode "
                                "(hold the open button for 5 s)?");
                }
                finishPair();
              } else if (currentMsg != nullptr && !dropExpiredPending(millis())) {
                // Check expiry here too, the watchdog only runs every 500 ms.
                // Detach before sending: on success sendMessage() deletes the message,
                // on failure it re-retains it via retainMessage() (no leak, no loss).
                eQ3Message::Message *pending = currentMsg;
                const uint32_t since = pendingSince;
                currentMsg = nullptr;
                if (!sendMessage(pending, false) && currentMsg == pending) {
                  pendingSince = since;  // keep the original expiry time
                }
              }
              break;
          }

          case 0x83: {
              ESP_LOGD(TAG, "Case 0x83");
              if (msgdata.length() < 3) {
                ESP_LOGW(TAG, "Status info message too short (len: %zu)", msgdata.length());
                break;
              }
              // status info
              eQ3Message::Status_Info_Message message;
              message.data = msgdata;
              std::string lockStatus;
              switch(message.getLockStatus()) {
                case 0: {
                  lockStatus = "UNKNOWN";
                  break;
                }
                case 1: {
                  lockStatus = "MOVING";
                  break;
                }
                case 2: {
                  lockStatus = "UNLOCKED";
                  break;
                }
                case 3: {
                  lockStatus = "LOCKED";
                  break;
                }
                case 4: {
                  lockStatus = "OPENED";
                  break;
                }
              }
              publish(this->lock_status_sensor_, lockStatus);
              publish(this->low_battery_sensor_, message.isBatteryLow() ? "true" : "false");
              ownRights = (int8_t) message.getUserRightType();
              publishIfChanged(this->user_rights_sensor_, RIGHTS_NAMES[ownRights]);
              publishIfChanged(this->auto_relock_mode_sensor_, RELOCK_MODE_NAMES[message.getAutoRelockMode()]);
#ifdef USE_EQIVA_KEY_BLE_ADMIN
              if (adminRefreshDue) {
                adminRefreshDue = false;
                uint8_t what = 0;
                if (this->user_list_sensor_ != nullptr || logAutoRead) what |= REFRESH_USERS;  // names for the log
                if (this->auto_relock_program_sensor_ != nullptr) what |= REFRESH_PROGRAM;
                if (this->mount_options_sensor_ != nullptr) what |= REFRESH_MOUNT;
                if (logAutoRead) what |= REFRESH_LOG;
                if (what != 0) scheduleRefresh(what);
              }
              {
                // Read the log after every lock movement (final state changed) to report its new entries.
                const int8_t lockState = (int8_t) message.getLockStatus();
                if (lockState >= 2 && lockState <= 4) {
                  if (logAutoRead && lastFinalLockStatus >= 0 && lockState != lastFinalLockStatus && ownRights == 3) {
                    startLogRead(false, false);
                  }
                  lastFinalLockStatus = lockState;
                }
              }
#endif
              {
                // MOVING: the final state follows via 0x05 -> status; keep the link meanwhile (Eco).
                const bool moving = message.getLockStatus() == 1;
                if (moving && !lockMoving) {
                  movingSince = millis();
                }
                lockMoving = moving;
                // Any status answer resets the Eco poll timer; a new random delay keeps
                // the polls of several locks apart (it only delays, never advances a poll).
                lastStatusAt = millis();
                statusJitter = esp_random() % 60000;
              }

              ESP_LOGD(TAG, "# Lock state: %d", message.getLockStatus());
              ESP_LOGD(TAG, "# Battery low: %s", message.isBatteryLow() ? "true" : "false");
              break;
          }

#ifdef USE_EQIVA_KEY_BLE_ADMIN
          case 0x8C: {  // USER_LIST_INFO: 21-byte records (header + 20-byte name)
              for (size_t i = 0; i + 21 <= msgdata.size(); i += 21) {
                applyUserRecord((uint8_t) msgdata[i], msgdata.substr(i + 1, 20));
              }
              publishUserList();
              break;
          }
          case 0x8F: {  // USER_INFO: one record with a variable-length name
              if (msgdata.empty()) {
                break;  // a malformed 7-byte frame decrypts to nothing
              }
              applyUserRecord((uint8_t) msgdata[0], msgdata.substr(1));
              publishUserList();
              break;
          }
          case 0x96: {  // AUTO_RELOCK_PROG_INFO
              if (msgdata.size() < 7) {
                ESP_LOGW(TAG, "Auto-relock program message too short (len: %zu)", msgdata.size());
                break;
              }
              const std::string program = eq3admin::formatRelockProgram(msgdata.substr(0, 7));
              ESP_LOGI(TAG, "Auto-relock program: %s", program.c_str());
              publishIfChanged(this->auto_relock_program_sensor_, program);
              break;
          }
          case 0x85: {  // MOUNT_OPTIONS_INFO: P0 bit0 left, bit1 horizontal; P1 lock turns
              if (msgdata.size() < 2) {
                ESP_LOGW(TAG, "Mount options message too short (len: %zu)", msgdata.size());
                break;
              }
              const std::string mount = eq3admin::formatMountOptions(msgdata.substr(0, 2));
              ESP_LOGI(TAG, "Mount options: %s", mount.c_str());
              publishIfChanged(this->mount_options_sensor_, mount);
              break;
          }
          case 0x93: {  // USER_PROG_INFO: P0 user, P1..P70 day blocks Mo..Su
              if (msgdata.size() < 71) {
                ESP_LOGW(TAG, "User program message too short (len: %zu)", msgdata.size());
                break;
              }
              eq3admin::DayProgram week[eq3admin::DAYS];
              for (int d = 0; d < eq3admin::DAYS; d++) {
                week[d] = eq3admin::decodeUserDay(msgdata.substr(1 + 10 * d, 10));
              }
              const int user = (uint8_t) msgdata[0];
              ESP_LOGI(TAG, "User program %d: %s", user, eq3admin::formatUserProgram(week).c_str());
              // also when unchanged: every read is visible
              publish(this->user_program_sensor_, eq3admin::formatUserProgramState(user, week));
              break;
          }
          case 0x99: {  // LOG_INFO: P0 page, up to 10 entries of 7 bytes, E6 == 0xFF ends the log
              handleLogPage(msgdata);
              break;
          }
#endif

          default: { // user info
              ESP_LOGD(TAG, "Case default");
              break;
          }
        }
        sendFragment();
      }
      break;
    }
    default: {
      ESP_LOGD(TAG, "OTHER EVENT %d", static_cast<int>(event));
      break;
    }
  }
  return true;
}
void EqivaKeyBle::init() {
    if(clientState.user_key.length() == 16) {
      sendNonce();
    } else {
      ESP_LOGE(TAG, "User Error: user_key missing or invalid (%u bytes), user_id %d", (unsigned) clientState.user_key.length(), clientState.user_id);
    }
}
void EqivaKeyBle::sendCommand(CommandType command) {
  if (command == REQUEST_STATUS) {
      requestStatus();
  } else {
      auto msg = new eQ3Message::CommandMessage((char) command);
      sendMessage(msg, false);
  }
}
// The lock sets its clock from every status request (the eqiva app sends the phone's local
// time with each one). Right after boot the ESP may not have a valid time yet: wait up to
// CLOCK_WAIT_MS after boot, then send anyway (YAMLs without a time source).
void EqivaKeyBle::requestStatus() {
  const bool timeValid = ::time(nullptr) >= MIN_VALID_TIME;
  if (!timeValid && !clockWaitOver) {
    if (millis() < CLOCK_WAIT_MS) {
      if (!statusDeferred) {
        ESP_LOGD(TAG, "Status request deferred until the time is valid (at most %u s after boot)",
                 (unsigned) (CLOCK_WAIT_MS / 1000));
      }
      statusDeferred = true;
      return;
    }
    clockWaitOver = true;
  }
  statusDeferred = false;
  if (!timeValid) {
    statusSentWithoutTime = true;
    if (!clockWarned) {
      clockWarned = true;
      ESP_LOGW(TAG, "Time not valid yet: lock clock wrong until it is (needs a time source, e.g. sntp)");
    }
  }
  sendMessage(new eQ3Message::StatusRequestMessage, false);
}

void EqivaKeyBle::identityChanged() {
  ownRights = -1;
  if (currentMsg != nullptr) {
    // Addressed to the previous lock/user; must never reach the new one (admin writes are irreversible).
    ESP_LOGW(TAG, "Dropping pending message 0x%02x: lock or user changed", (uint8_t) currentMsg->id);
    delete currentMsg;
    currentMsg = nullptr;
  }
#ifdef USE_EQIVA_KEY_BLE_ADMIN
  for (auto &u : users) u = eq3admin::UserEntry();
  refreshDue = 0;
  if (!programWrites.empty()) {
    ESP_LOGW(TAG, "Dropping %u unsent program writes: lock or user changed", (unsigned) programWrites.size());
  }
  programWrites.clear();
  programAwaitingAnswer = false;
  programReadMask = 0;
  logPage = -1;
  logVerifying = false;
  logPageSent = false;
  logReadAgain = false;
  logReadAgainPublish = false;
  logPublishNext = -1;
  logRead.clear();
  logKnown.clear();
  logBaseline = false;        // the new lock's first read is a baseline again (no on_log_entry)
  logRetryDue = false;
  logRetryPublish = false;
  logDropRetries = 0;
  lastFinalLockStatus = -1;
  adminRefreshDue = true;  // load the admin sensors again after the new lock's first status
#endif
}

void EqivaKeyBle::applySettings() {
    auto * msg = new eQ3Message::Mount_Options_Set_Message;
    sendMessage(msg, false);
#ifdef USE_EQIVA_KEY_BLE_ADMIN
    if (this->mount_options_sensor_ != nullptr) scheduleRefresh(REFRESH_MOUNT);  // read back what the lock stored
#endif
}
void EqivaKeyBle::startPair() {
    if (clientState.card_key.length() > 0) {
      clientState.user_id = 255;
      clientState.user_key.clear();
      clientState.remote_session_nonce.clear();
      // 16 random bytes from the hardware RNG. Previously rand() seeded with time(NULL)
      // over [0-9a-z] only, which made the key guessable from the pairing time.
      uint8_t key[16];
      esp_fill_random(key, sizeof(key));
      clientState.user_key = std::string((char *) key, sizeof(key));
      ESP_LOGI(TAG, "Please press and hold open button for 5 seconds to enter pairing mode");
      ESP_LOGI(TAG, "Trying to pair...");
      init();
      finishPair();
    } else {
      ESP_LOGI(TAG, "Card key missing!");
    }

}

void EqivaKeyBle::finishPair() {
    if (sendingNonce == false && clientState.remote_session_nonce.length() > 0) {
      auto *message = new eQ3Message::PairingRequestMessage();
      message->data.append(1, clientState.user_id);   
      std::string cardKey = hexstring_to_string(clientState.card_key);
      std::string encrypted_pair_key = crypt_data(clientState.user_key, 0x04, clientState.remote_session_nonce, clientState.local_security_counter, cardKey);
      if (encrypted_pair_key.length() < 22)
          encrypted_pair_key.append(22 - encrypted_pair_key.length(), 0);
      message->data.append(encrypted_pair_key);

      // counter
      message->data.append(1, (char) (clientState.local_security_counter >> 8));
      message->data.append(1, (char) (clientState.local_security_counter));

      // auth value
      std::string  extra;
      extra.append(1, clientState.user_id);
      extra.append(clientState.user_key);
      if (extra.length() < 23)
          extra.append(23 - extra.length(), 0);
      std::string auth_value = compute_auth_value(extra, 0x04, clientState.remote_session_nonce, clientState.local_security_counter, cardKey);
      message->data.append(auth_value);
      sendMessage(message, false);
    } else {
      requestPair = true;
    }
  }

void EqivaKeyBle::sendNonce() {
    // Only when connected; SEARCH_CMPL calls init() after every (re)connect anyway.
    if (this->state() != espbt::ClientState::ESTABLISHED || write == nullptr) {
      sendingNonce = false;
      return;
    }
    // Fragments still queued were encrypted for the old session.
    while (!sendQueue.empty()) {
      sendQueue.pop();
    }
    sending = 0;
    awaitingAck = false;
    sendingNonce = true;
    nonceSentAt = millis();
    clientState.local_session_nonce.clear();
    for (int i = 0; i < 8; i++)
        clientState.local_session_nonce.append(1, (char) esp_random());

    auto *noncemsg = new eQ3Message::Connection_Request_Message;
    sendMessage(noncemsg, true);
}

bool EqivaKeyBle::sendMessage(eQ3Message::Message *msg, bool nonce) {
    const bool connected = this->state() == espbt::ClientState::ESTABLISHED && write != nullptr;
    if (((sendingNonce == false && clientState.remote_session_nonce.length() > 0) || nonce) && connected) {
      ESP_LOGD(TAG, "Start send message");
      std::string data;
      if (msg->isSecure()) {
          std::string padded_data;
          padded_data.append(msg->encode(&clientState));
          int pad_to = generic_ceil(padded_data.length(), 15, 8);
          if (pad_to > padded_data.length())
              padded_data.append(pad_to - padded_data.length(), 0);
          // crypt_data(padded_data, msg->id, clientState.remote_session_nonce, clientState.local_security_counter, clientState.user_key);
          data.append(1, msg->id);
          data.append(crypt_data(padded_data, msg->id, clientState.remote_session_nonce, clientState.local_security_counter, clientState.user_key));
          data.append(1, (char) (clientState.local_security_counter >> 8));
          data.append(1, (char) clientState.local_security_counter);
          data.append(compute_auth_value(padded_data, msg->id, clientState.remote_session_nonce, clientState.local_security_counter, clientState.user_key));
          clientState.local_security_counter++;
      } else {
          data.append(1, msg->id);
          data.append(msg->encode(&clientState));
      }
    
      // fragment
      int chunks = data.length() / 15;
      if (data.length() % 15 > 0)
          chunks += 1;

      ESP_LOGD(TAG, "Start create fragments");
      for (int i = 0; i < chunks; i++) {
          eQ3Message::MessageFragment frag;
          frag.data.append(1, (i ? 0 : 0x80) + (chunks - 1 - i)); // fragment status byte
          frag.data.append(data.substr(i * 15, 15));
          if (frag.data.length() < 16)
              frag.data.append(16 - (frag.data.length() % 16), 0);  // padding
          sendQueue.push(frag);
      }
      // Queue all fragments before the first write: a synchronous write failure can then
      // clear the whole message, and no fragment is pushed after a renegotiation.
      sendFragment();
      delete msg;
      return true;
    } else {
      ESP_LOGI(TAG, "Retaining message...");
      if (sendingNonce) {
        ESP_LOGI(TAG, "Reason: exchanging nonce");
      }
      if (clientState.remote_session_nonce.length() == 0) {
        ESP_LOGI(TAG, "Reason: no remote session");
      }
      if (!connected) {
        ESP_LOGI(TAG, "Reason: lock not connected");
      }
      retainMessage(msg);
      if (!connected && powerMode == POWER_ECO) {
        ecoRequestConnect();  // connect now instead of waiting for the next watchdog tick
      }
      // Connected but without session (e.g. after an auth mismatch or a write failure):
      // renegotiate now. Timeouts (nonce / write) are handled by watchdog().
      if (connected && !sendingNonce && clientState.remote_session_nonce.empty() &&
          clientState.user_key.length() == 16) {
        init();
      }
      return false;
    }
}

// Takes ownership of msg. Only one message is kept until the next successful
// nonce exchange (see case 0x03 in gattc_event_handler).
void EqivaKeyBle::retainMessage(eQ3Message::Message *msg) {
    if (msg == nullptr || msg == currentMsg) {
      return;
    }
    // Nonce requests are regenerated by init()/sendNonce() on every (re)connect.
    // A retained one would later be sent as a regular message with a stale nonce
    // and could displace a pending user command.
    if (msg->id == 0x02) {
      delete msg;
      return;
    }
    if (currentMsg != nullptr) {
      // A pending lock command is only replaced by another lock command; read requests
      // (status, user list, auto-relock program, mount options, user program) never replace a pending message.
      const bool commandPending = currentMsg->id == (char) 0x87;
      if ((commandPending && msg->id != (char) 0x87) || isReadRequest(msg->id)) {
        if (msg->id == (char) 0x82) {
          ESP_LOGD(TAG, "Dropping status request, keeping pending message 0x%02x", (uint8_t) currentMsg->id);
        } else {
          ESP_LOGW(TAG, "Dropping message 0x%02x, keeping pending message 0x%02x", (uint8_t) msg->id,
                   (uint8_t) currentMsg->id);
        }
        delete msg;
        return;
      }
      ESP_LOGW(TAG, "Replacing pending message 0x%02x with 0x%02x", (uint8_t) currentMsg->id, (uint8_t) msg->id);
#ifdef USE_EQIVA_KEY_BLE_ADMIN
      if (currentMsg->id == (char) 0x82) {
        scheduleRefresh(REFRESH_STATUS);  // an admin write replaced the status request: read it afterwards
      }
#endif
      delete currentMsg;
    }
    currentMsg = msg;
    pendingSince = millis();
}

void EqivaKeyBle::sendFragment() {
    const uint32_t now = millis();
    if (this->state() != espbt::ClientState::ESTABLISHED || write == nullptr) {
      return;
    }
    if (sending != 0 && now - sending <= SEND_TIMEOUT_MS) {
      return;  // previous write not confirmed yet
    }
    std::string data;
    if (ackPending) {
      // FRAGMENT_ACK for an incoming fragment: plain frame [0x80][0x00][status], zero-padded.
      ackPending = false;
      data.assign(16, '\0');
      data[0] = (char) 0x80;
      data[2] = ackStatus;
    } else {
      if (sendQueue.empty()) {
        return;
      }
      if (awaitingAck) {
        if (now - awaitingAckSince <= SEND_TIMEOUT_MS) {
          return;  // the lock has not acknowledged our previous fragment yet
        }
        ESP_LOGW(TAG, "No fragment ack from the lock, sending the next fragment anyway");
        awaitingAck = false;
      }
      data = sendQueue.front().data;
      sendQueue.pop();
      // The lock acknowledges every fragment except the last one (remaining count != 0).
      if ((data[0] & 0x7F) != 0) {
        awaitingAck = true;
        awaitingAckStatus = data[0];
        awaitingAckSince = now;
      }
    }
    sending = now == 0 ? 1 : now;  // 0 means "nothing in flight"
    ESP_LOGD(TAG, "Sending fragment: %s", string_to_hex(data).c_str());
    esp_err_t err = write->write_value((uint8_t *) (data.c_str()), 16, ESP_GATT_WRITE_TYPE_RSP);
    if (err != ESP_OK) {
      sending = 0;
      handleWriteFailure(err);
    }
}

// A fragment write failed: the message in flight is incomplete and the lock discards it.
// Drop the session; it is renegotiated by the next sendMessage() (retain branch) or by
// watchdog() if a message is pending. Never renegotiate here: a synchronous failure would
// recurse (init -> sendNonce -> sendMessage -> sendFragment) and escalate transient
// congestion to an immediate disconnect. After MAX_WRITE_FAILURES in a row reconnect.
// The counter is reset only by a successful ack or resetSession(), never here.
void EqivaKeyBle::handleWriteFailure(int err) {
    if (++writeFailures >= MAX_WRITE_FAILURES) {
      ESP_LOGW(TAG, "Write failed %u times in a row (last error %d), reconnecting", (unsigned) writeFailures, err);
      this->disconnect();
      return;
    }
    ESP_LOGW(TAG, "Write failed (error %d), session dropped; the message in flight is lost", err);
    while (!sendQueue.empty()) {
      sendQueue.pop();
    }
    sending = 0;
    ackPending = false;
    awaitingAck = false;
    rxBuffer.clear();
    rxRemaining = -1;
    sendingNonce = false;
    clientState.remote_session_nonce.clear();
}

// open/unlock must not run long after the request; lock/status keep waiting (Human decision).
// id 0x87 is only used by eQ3Message::CommandMessage (see eQ3_message.cpp), so the cast is safe.
bool EqivaKeyBle::isExpiringCommand(eQ3Message::Message *msg) {
    if (msg == nullptr || msg->id != (char) 0x87) {
      return false;
    }
    const char command = static_cast<eQ3Message::CommandMessage *>(msg)->command;
    return command == (char) UNLOCK || command == (char) OPEN;
}

// Drops a pending open/unlock whose command_timeout has passed. Returns true if dropped.
// command_timeout: 0s disables the expiry.
bool EqivaKeyBle::dropExpiredPending(uint32_t now) {
    if (commandTimeout == 0 || !isExpiringCommand(currentMsg) || now - pendingSince <= commandTimeout) {
      return false;
    }
    const bool open = static_cast<eQ3Message::CommandMessage *>(currentMsg)->command == (char) OPEN;
    ESP_LOGW(TAG, "Pending %s dropped: lock not reachable within %u ms", open ? "open" : "unlock",
             (unsigned) commandTimeout);
    delete currentMsg;
    currentMsg = nullptr;
    return true;
}

void EqivaKeyBle::set_power_mode(uint8_t mode) {
  if (mode > POWER_ECO || mode == powerMode) {
    return;
  }
  static const char *const MODES[] = {"fast", "balanced", "eco"};
  powerMode = mode;
  lastActivity = millis();
  ecoConnectRequested = false;
  // A link that got the Balanced parameters keeps them until it is re-established. For Fast,
  // reconnect once the link is idle (watchdog); Eco disconnects when idle anyway.
  reconnectForDefaults = mode == POWER_FAST && connParamsApplied;
  ESP_LOGI(TAG, "Power mode: %s", MODES[mode]);
  // Fast/Balanced keep the lock connected like before; Eco connects on demand.
  this->set_auto_connect(mode != POWER_ECO);
}

// Eco: keep the lock disconnected unless a message or a pairing waits.
void EqivaKeyBle::ecoRequestConnect() {
  bool wanted = this->get_address() > 1 &&
                (requestPair || (currentMsg != nullptr && clientState.user_key.length() == 16));
#ifdef USE_EQIVA_KEY_BLE_ADMIN
  // Program writes are not retained (currentMsg stays nullptr): a pending week needs its own connect.
  wanted = wanted || (this->get_address() > 1 && !programWrites.empty() && clientState.user_key.length() == 16);
#endif
  // Fallback: connect as soon as the lock advertises (e.g. it was out of range).
  this->set_auto_connect(wanted);
  if (!wanted) {
    ecoConnectRequested = false;
    return;
  }
  if (!ecoConnectRequested && this->state() == espbt::ClientState::IDLE) {
    ecoConnectRequested = true;
    ESP_LOGD(TAG, "Eco: connecting for a pending message");
    // Same path as a discovered device: the tracker stops the scan, prefers BT in the
    // WiFi/BT coexistence and calls connect(); scanning resumes afterwards.
    this->set_state(espbt::ClientState::DISCOVERED);
  }
}

// Balanced: ask the lock for a longer connection interval, once per link.
void EqivaKeyBle::applyBalancedParams() {
  connParamsApplied = true;  // once per link, also on error (no retry storm)
  connParamsAt = millis();
  const uint16_t minInt = balancedInterval;
  const uint16_t maxInt = balancedInterval + balancedInterval / 4;
  // Supervision timeout in 10 ms units: >= 6 s (Bluedroid default) and >= 6 max intervals
  // (6 * 1.25 ms = 0.75 * 10 ms).
  uint32_t timeout = (uint32_t) maxInt * 3 / 4 + 1;
  if (timeout < 600) timeout = 600;
  if (timeout > 3200) timeout = 3200;
  esp_ble_conn_update_params_t params = {};
  memcpy(params.bda, this->remote_bda_, sizeof(esp_bd_addr_t));
  params.min_int = minInt;
  params.max_int = maxInt;
  params.latency = 0;
  params.timeout = (uint16_t) timeout;
  esp_err_t err = esp_ble_gap_update_conn_params(&params);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "Balanced: connection parameter update failed (%d)", err);
  } else {
    ESP_LOGD(TAG, "Balanced: requested interval %u-%u ms", (unsigned) (minInt * 5 / 4), (unsigned) (maxInt * 5 / 4));
  }
}

void EqivaKeyBle::watchdog() {
  const uint32_t now = millis();

  // Runs regardless of the connection state: the typical case is an unreachable lock.
  dropExpiredPending(now);

  // Status request deferred after boot until the time is valid (see requestStatus()).
  if (statusDeferred && (::time(nullptr) >= MIN_VALID_TIME || now >= CLOCK_WAIT_MS)) {
    requestStatus();
  }
  // A status went out with an invalid time (late time sync): correct the lock clock once.
  if (statusSentWithoutTime && ::time(nullptr) >= MIN_VALID_TIME) {
    statusSentWithoutTime = false;
    ESP_LOGI(TAG, "Time is valid now, correcting the lock clock");
    requestStatus();
  }

  if (powerMode == POWER_ECO) {
    // Periodic status poll; the retained request triggers the connect below.
    if (ecoStatusInterval != 0 && now - lastStatusAt > ecoStatusInterval + statusJitter &&
        clientState.user_key.length() == 16 && this->get_address() > 1) {
      lastStatusAt = now;
      ESP_LOGD(TAG, "Eco: periodic status request");
      sendCommand(REQUEST_STATUS);
    }
    ecoRequestConnect();
  }

#ifdef USE_EQIVA_KEY_BLE_ADMIN
  if (logPage >= 0) {
    const bool retained = currentMsg != nullptr && currentMsg->id == (char) 0x98;  // not sent yet
    if (retained) {
      logPageSentAt = now;  // the retry and answer timers start when the request really goes out
    }
    if (logPageSent && !retained && now - logPageSentAt > LOG_PAGE_RETRY_MS) {
      // Answer lost (dropped/incomplete frame, refusal, session lost while the link stayed up): ask again.
      if (logPageRetries < LOG_PAGE_RETRIES) {
        logPageRetries++;
        logPageSent = false;
        ESP_LOGD(TAG, "No answer for log page %d, asking again (%u/%u)", logPage, (unsigned) logPageRetries,
                 (unsigned) LOG_PAGE_RETRIES);
        sendLogPage();
      } else {
        dropLogRead("no answer from the lock");
      }
    } else if (now - logActivityAt > LOG_READ_TIMEOUT_MS) {
      dropLogRead("no progress");
    }
  } else if (logRetryDue && now - logDroppedAt > LOG_RETRY_AFTER_MS) {
    logRetryDue = false;
    const bool publishPages = logRetryPublish;
    logRetryPublish = false;
    if (ownRights < 0 || ownRights == 3) {
      ESP_LOGD(TAG, "Reading the log again after a dropped read");
      startLogRead(publishPages, false);
    }
  }
  if (logPublishNext >= 0) {
    publishNextLogPage();
  }
  if (!programWrites.empty()) {
    sendNextProgramWrite(now);
  }
  // Re-read admin data after a change or after boot: one request at a time and only while
  // nothing else is pending, queued or being received - and not between the writes of a week,
  // while the last write still waits for its answer or while a log page answer is outstanding.
  if (refreshDue != 0 && now - refreshSince >= ADMIN_REFRESH_DELAY_MS && currentMsg == nullptr &&
      sendQueue.empty() && !sendingNonce && rxRemaining < 0 && programWrites.empty() &&
      !(programAwaitingAnswer && now - programSentAt < PROGRAM_ANSWER_TIMEOUT_MS) &&
      !(logPageSent && now - logPageSentAt < PROGRAM_ANSWER_TIMEOUT_MS)) {
    runRefresh();
  }
#endif

  if (this->state() != espbt::ClientState::ESTABLISHED || write == nullptr) {
    return;
  }

  if (rxRemaining > 0 && now - rxSince > RX_TIMEOUT_MS) {
    ESP_LOGW(TAG, "Incomplete frame from the lock (%d fragments missing), dropped", rxRemaining);
    rxBuffer.clear();
    rxRemaining = -1;
  }

  // Nonce answer (0x03) missing: request again via init() (checks the user key),
  // reconnect after MAX_NONCE_RETRIES resends.
  if (sendingNonce) {
    if (now - nonceSentAt > SEND_TIMEOUT_MS) {
      if (++nonceRetries > MAX_NONCE_RETRIES) {
        ESP_LOGW(TAG, "No nonce answer after %u resends, reconnecting", (unsigned) MAX_NONCE_RETRIES);
        this->disconnect();  // resetSession() on CLOSE/DISCONNECT/SEARCH_CMPL resets the counter
        return;
      }
      ESP_LOGI(TAG, "Nonce timeout, sending again (%u/%u)", (unsigned) nonceRetries, (unsigned) MAX_NONCE_RETRIES);
      init();
    }
    return;
  }

  // Write ack missing: release the send lock (previous behaviour after 3 s, but no longer
  // dependent on the next BLE event). Then keep the queue moving whenever it is not empty;
  // sendFragment() gates itself on SEND_TIMEOUT_MS. This also covers notifications that
  // cleared `sending` but returned early without sending (short/malformed/auth mismatch).
  if (sending != 0 && now - sending > SEND_TIMEOUT_MS) {
    ESP_LOGW(TAG, "Write timeout, continuing with the next fragment");
    sending = 0;
  }
  if (!sendQueue.empty() || ackPending) {
    sendFragment();
  }

  // Message or pairing waiting but no session (e.g. after an auth mismatch or a failed
  // nonce write): renegotiate. Bounded by nonceRetries / writeFailures.
  if ((currentMsg != nullptr || requestPair) && clientState.remote_session_nonce.empty() &&
      clientState.user_key.length() == 16) {
    ESP_LOGI(TAG, "No session, renegotiating nonce");
    init();
  }

  // Idle handling (Eco disconnect, Balanced parameter update, reconnect for Fast defaults).
  // In plain Fast none of the branches below does anything.
  bool busy = (currentMsg != nullptr && clientState.user_key.length() == 16) || requestPair ||
              sending != 0 || !sendQueue.empty() || (lockMoving && now - movingSince < MOVING_HOLD_MS) ||
              ackPending || awaitingAck || rxRemaining > 0;
#ifdef USE_EQIVA_KEY_BLE_ADMIN
  busy = busy || !programWrites.empty() || logPage >= 0;  // Eco: keep the link until the week is written / the log is read
#endif
  if (busy) {
    lastActivity = now;
    return;
  }
  if (reconnectForDefaults) {
    reconnectForDefaults = false;
    ESP_LOGD(TAG, "Fast: reconnecting to restore the default connection parameters");
    this->disconnect();  // auto_connect (Fast) reconnects
    return;
  }
  if (powerMode == POWER_ECO && now - lastActivity > idleTimeout) {
    ESP_LOGD(TAG, "Eco: idle for %u ms, disconnecting", (unsigned) idleTimeout);
    this->set_auto_connect(false);
    this->disconnect();
    return;
  }
  if (powerMode == POWER_BALANCED && !connParamsApplied && !clientState.remote_session_nonce.empty() &&
      now - lastActivity > BALANCED_SETTLE_MS) {
    applyBalancedParams();
    return;
  }
  if (connParamsApplied && !connParamsChecked && now - connParamsAt > BALANCED_CHECK_MS) {
    // The GAP update event never reaches the client: read the parameters back to confirm.
    connParamsChecked = true;
    esp_gap_conn_params_t current = {};
    if (esp_ble_get_current_conn_params(this->remote_bda_, &current) == ESP_OK) {
      ESP_LOGD(TAG, "Balanced: connection interval now %u ms (latency %u, timeout %u ms)",
               (unsigned) (current.interval * 5 / 4), (unsigned) current.latency, (unsigned) (current.timeout * 10));
    }
  }
}

#ifdef USE_EQIVA_KEY_BLE_ADMIN
static std::string lowerCase(std::string text) {
  for (char &c : text) c = (char) tolower((unsigned char) c);
  return text;
}

// Refuse locally if the last status answer said this ESP is not an admin on the lock.
bool EqivaKeyBle::adminAllowed(const char *what) {
  if (ownRights >= 0 && ownRights != 3) {
    ESP_LOGW(TAG, "%s refused: this ESP is not an admin on the lock (rights %s)", what, RIGHTS_NAMES[ownRights]);
    return false;
  }
  return true;
}

bool EqivaKeyBle::checkUser(int user, const char *what) {
  if (user < 0 || user >= eq3admin::MAX_USERS) {
    ESP_LOGE(TAG, "%s: user_id %d out of range (0-7)", what, user);
    return false;
  }
  return true;
}

// Retained (no link/session): the reconnect then sends only this message instead of the status
// request at connect, and status polls are dropped meanwhile - read the status afterwards.
void EqivaKeyBle::sendAdmin(eQ3Message::Message *msg) {
  if (!sendMessage(msg, false)) {
    scheduleRefresh(REFRESH_STATUS);
  }
}

void EqivaKeyBle::applyUserRecord(uint8_t header, const std::string &raw) {
  const uint8_t n = header & 0x0F;
  if (n >= eq3admin::MAX_USERS) {
    return;
  }
  eq3admin::UserEntry &u = users[n];
  u.known = true;
  u.deleted = (header & 0x40) != 0;
  u.rights = (header >> 4) & 0x03;
  u.name = eq3admin::userName(raw);
  if (u.deleted) {
    ESP_LOGD(TAG, "User %u: free slot", n);
  } else {
    ESP_LOGI(TAG, "User %u: %s (%s)", n, u.name.c_str(), RIGHTS_NAMES[u.rights]);
  }
}

void EqivaKeyBle::publishUserList() {
  publishIfChanged(this->user_list_sensor_, eq3admin::formatUserList(users, eq3admin::MAX_USERS));
}

void EqivaKeyBle::scheduleRefresh(uint8_t what) {
  refreshDue |= what;
  refreshSince = millis();
}

void EqivaKeyBle::runRefresh() {
  refreshSince = millis();  // the next refresh request follows at least ADMIN_REFRESH_DELAY_MS later
  if (refreshDue & REFRESH_USERS) {
    refreshDue &= ~REFRESH_USERS;
    requestUserList();
  } else if (refreshDue & REFRESH_PROGRAM) {
    refreshDue &= ~REFRESH_PROGRAM;
    requestAutoRelockProgram();
  } else if (refreshDue & REFRESH_MOUNT) {
    refreshDue &= ~REFRESH_MOUNT;
    requestMountOptions();
  } else if (refreshDue & REFRESH_USER_PROGRAM) {
    refreshDue &= ~REFRESH_USER_PROGRAM;
    for (int user = 0; user < eq3admin::MAX_USERS; user++) {
      if (programReadMask & (1 << user)) {
        programReadMask &= (uint8_t) ~(1 << user);
        if (programReadMask != 0) {
          scheduleRefresh(REFRESH_USER_PROGRAM);  // the other users follow, one at a time
        }
        requestUserProgram(user);
        break;
      }
    }
  } else if (refreshDue & REFRESH_STATUS) {
    refreshDue &= ~REFRESH_STATUS;
    requestStatus();
  } else if (refreshDue & REFRESH_LOG) {  // last: a running read lets the other reads (read-backs) go first
    refreshDue &= ~REFRESH_LOG;
    if (logPage < 0) {
      if (adminAllowed("Log read")) startLogRead(false, true);  // automatic read (boot baseline)
    } else if (!logPageSent) {
      sendLogPage();  // page of the running read held back by sendLogPage() or a lost link
    }
  }
}

void EqivaKeyBle::requestUserList() {
  if (!adminAllowed("User list request")) return;
  if (currentMsg != nullptr) {
    // e.g. the status request retained at connect: read the list right after it instead of
    // being dropped by retainMessage() (read requests never replace a pending message).
    ESP_LOGD(TAG, "User list request queued behind pending message 0x%02x", (uint8_t) currentMsg->id);
    scheduleRefresh(REFRESH_USERS);
    return;
  }
  // Removed users must disappear even if the lock does not send free slots.
  for (auto &u : users) u = eq3admin::UserEntry();
  ESP_LOGD(TAG, "Requesting the user list");
  sendAdmin(new eQ3Message::RawMessage((char) 0x8B, ""));
}

void EqivaKeyBle::setUserName(int user, const std::string &name) {
  if (!checkUser(user, "Rename") || !adminAllowed("Rename")) return;
  const std::string cut = eq3admin::truncateUtf8(name, 20);
  if (cut.size() < name.size()) {
    ESP_LOGW(TAG, "User name cut to 20 bytes: %s", cut.c_str());
  }
  std::string payload(1, (char) user);
  payload.append(cut);
  payload.append(21 - payload.size(), '\0');
  ESP_LOGI(TAG, "Renaming user %d to '%s'", user, cut.c_str());
  sendAdmin(new eQ3Message::RawMessage((char) 0x90, payload));
  if (this->user_list_sensor_ != nullptr) scheduleRefresh(REFRESH_USERS);
}

void EqivaKeyBle::setUserRights(int user, const std::string &rights) {
  // Not "INPUT": that is a macro in the Arduino core.
  static const char *const RIGHTS_INPUT[] = {"blocked", "timed", "permanent", "admin"};
  if (!checkUser(user, "Set rights")) return;
  const std::string value = lowerCase(rights);
  int r = -1;
  for (int i = 0; i < 4; i++) {
    if (value == RIGHTS_INPUT[i]) r = i;
  }
  if (r < 0) {
    ESP_LOGE(TAG, "Set rights: unknown rights '%s' (blocked, timed, permanent, admin)", rights.c_str());
    return;
  }
  if (user == (uint8_t) clientState.user_id) {
    ESP_LOGE(TAG, "Set rights: user %d is this ESP itself, refused (as in the eqiva app)", user);
    return;
  }
  if (!adminAllowed("Set rights")) return;
  ESP_LOGI(TAG, "Setting rights of user %d to %s", user, RIGHTS_NAMES[r]);
  sendAdmin(new eQ3Message::RawMessage((char) 0x91, std::string(1, (char) ((r << 4) | (user & 0x0F)))));
  if (this->user_list_sensor_ != nullptr) scheduleRefresh(REFRESH_USERS);
}

void EqivaKeyBle::removeUser(int user) {
  if (!checkUser(user, "Remove user")) return;
  if (user == (uint8_t) clientState.user_id) {
    ESP_LOGE(TAG, "Remove user: user %d is this ESP itself, refused (as in the eqiva app)", user);
    return;
  }
  if (!adminAllowed("Remove user")) return;
  ESP_LOGI(TAG, "Removing user %d", user);
  sendAdmin(new eQ3Message::RawMessage((char) 0x8D, std::string(1, (char) (user & 0x0F))));
  if (this->user_list_sensor_ != nullptr) scheduleRefresh(REFRESH_USERS);
}

void EqivaKeyBle::setAutoRelockMode(const std::string &mode) {
  static const char *const MODE_INPUT[] = {"normal", "always", "program"};
  const std::string value = lowerCase(mode);
  int m = -1;
  for (int i = 0; i < 3; i++) {
    if (value == MODE_INPUT[i]) m = i;
  }
  if (m < 0) {
    ESP_LOGE(TAG, "Auto-relock mode: unknown mode '%s' (normal, always, program)", mode.c_str());
    return;
  }
  if (!adminAllowed("Auto-relock mode")) return;
  ESP_LOGI(TAG, "Setting auto-relock mode %s", RELOCK_MODE_NAMES[m]);
  sendAdmin(new eQ3Message::RawMessage((char) 0x88, std::string(1, (char) m)));
  scheduleRefresh(REFRESH_STATUS);  // the mode is part of the status answer
}

void EqivaKeyBle::requestAutoRelockProgram() {
  if (!adminAllowed("Auto-relock program request")) return;
  if (currentMsg != nullptr) {  // same as requestUserList(): run after the pending message
    ESP_LOGD(TAG, "Auto-relock program request queued behind pending message 0x%02x", (uint8_t) currentMsg->id);
    scheduleRefresh(REFRESH_PROGRAM);
    return;
  }
  ESP_LOGD(TAG, "Requesting the auto-relock program");
  sendAdmin(new eQ3Message::RawMessage((char) 0x95, ""));
}

void EqivaKeyBle::setAutoRelockProgram(const std::string &from, const std::string &until) {
  int fromMinutes = 0;
  int untilMinutes = 0;
  if (!eq3admin::parseQuarterHour(from, fromMinutes) || !eq3admin::parseQuarterHour(until, untilMinutes)) {
    ESP_LOGE(TAG, "Auto-relock program: times must be HH:MM in 15-minute steps (got '%s' - '%s')", from.c_str(),
             until.c_str());
    return;
  }
  if (!adminAllowed("Auto-relock program")) return;
  ESP_LOGI(TAG, "Setting auto-relock program %s-%s", from.c_str(), until.c_str());
  sendAdmin(new eQ3Message::RawMessage((char) 0x97, eq3admin::encodeRelockProgram(fromMinutes, untilMinutes)));
  if (this->auto_relock_program_sensor_ != nullptr) scheduleRefresh(REFRESH_PROGRAM);
}

void EqivaKeyBle::requestMountOptions() {
  if (!adminAllowed("Mount options request")) return;
  if (currentMsg != nullptr) {  // same as requestUserList(): run after the pending message
    ESP_LOGD(TAG, "Mount options request queued behind pending message 0x%02x", (uint8_t) currentMsg->id);
    scheduleRefresh(REFRESH_MOUNT);
    return;
  }
  ESP_LOGD(TAG, "Requesting the mount options");
  sendAdmin(new eQ3Message::RawMessage((char) 0x84, ""));
}

void EqivaKeyBle::requestUserProgram(int user) {
  if (!checkUser(user, "User program request") || !adminAllowed("User program request")) return;
  // Queued (read later by runRefresh) while anything is pending, and while the last program write
  // still waits for its answer: a read sent earlier could overtake it (the refresh gate waits too).
  if (currentMsg != nullptr || !programWrites.empty() ||
      (programAwaitingAnswer && millis() - programSentAt < PROGRAM_ANSWER_TIMEOUT_MS)) {
    ESP_LOGD(TAG, "Program request of user %d queued", user);
    programReadMask |= (uint8_t) (1 << user);
    scheduleRefresh(REFRESH_USER_PROGRAM);
    return;
  }
  ESP_LOGD(TAG, "Requesting the program of user %d", user);
  programReadMask &= (uint8_t) ~(1 << user);  // read now: no second read of this user from the queue
  sendAdmin(new eQ3Message::RawMessage((char) 0x92, std::string(1, (char) user)));
}

void EqivaKeyBle::setUserProgram(int user, const std::string &program) {
  if (!checkUser(user, "User program")) return;
  eq3admin::DayProgram week[eq3admin::DAYS];
  std::string error;
  if (!eq3admin::parseUserProgram(program, week, error)) {
    ESP_LOGE(TAG, "User program for user %d: %s", user, error.c_str());
    return;
  }
  if (!adminAllowed("User program")) return;
  if (!programWrites.empty()) {
    ESP_LOGW(TAG, "User program: replacing %u unsent writes of user %d", (unsigned) programWrites.size(),
             programWriteUser);
  }
  programWrites.clear();
  for (const std::string &payload : eq3admin::buildUserProgramWrites(user, week)) {
    programWrites.push_back(payload);
  }
  programWriteUser = (int8_t) user;
  programQueuedAt = millis();
  // programSentAt / programAwaitingAnswer stay as they are: a write still waiting for its answer
  // keeps the pacing; their initial values mean "send at the next watchdog tick".
  ESP_LOGI(TAG, "Setting the program of user %d: %s (%u messages)", user, eq3admin::formatUserProgram(week).c_str(),
           (unsigned) programWrites.size());
}

void EqivaKeyBle::sendNextProgramWrite(uint32_t now) {
  if (now - programQueuedAt > PROGRAM_QUEUE_TIMEOUT_MS) {
    ESP_LOGW(TAG, "Program of user %d: %u writes not sent within %u s, dropped (read the program to check)",
             programWriteUser, (unsigned) programWrites.size(), (unsigned) (PROGRAM_QUEUE_TIMEOUT_MS / 1000));
    programWrites.clear();
    if (this->user_program_sensor_ != nullptr && programWriteUser >= 0) {
      programReadMask |= (uint8_t) (1 << programWriteUser);
      scheduleRefresh(REFRESH_USER_PROGRAM);  // show the real (possibly partial) state
    }
    return;
  }
  const uint32_t since = now - programSentAt;
  if (since < PROGRAM_WRITE_MIN_MS || (programAwaitingAnswer && since < PROGRAM_ANSWER_TIMEOUT_MS)) return;
  if (currentMsg != nullptr || !sendQueue.empty() || sendingNonce || rxRemaining >= 0) return;
  if (logPageSent && now - logPageSentAt < PROGRAM_ANSWER_TIMEOUT_MS) return;  // its 0x99 would count as the write's answer
  // Writes are sent only with a session (a retained write would be replaced by the next one).
  const bool linkUp = this->state() == espbt::ClientState::ESTABLISHED && write != nullptr;
  if (!linkUp || clientState.remote_session_nonce.empty()) {
    if (linkUp && clientState.user_key.length() == 16) {
      init();  // link up but no session (write failure, auth mismatch): renegotiate, bounded by the nonce retries
    } else if (powerMode == POWER_ECO) {
      ecoRequestConnect();  // connects because programWrites is pending (see ecoRequestConnect)
    }
    return;
  }
  const std::string payload = programWrites.front();
  programWrites.pop_front();
  programSentAt = now;
  programAwaitingAnswer = true;
  ESP_LOGD(TAG, "Writing the program of user %d, days 0x%02x", programWriteUser, (uint8_t) payload[1]);
  sendAdmin(new eQ3Message::RawMessage((char) 0x94, payload));
  if (programWrites.empty() && this->user_program_sensor_ != nullptr) {
    programReadMask |= (uint8_t) (1 << programWriteUser);
    scheduleRefresh(REFRESH_USER_PROGRAM);  // read back what the lock stored
  }
}

void EqivaKeyBle::requestLog() {
  if (!adminAllowed("Log request")) return;
  startLogRead(true, true);
}

// lock_log from the last complete read, without BLE traffic; reads first if there is none yet.
void EqivaKeyBle::publishLog() {
  if (this->lock_log_sensor_ == nullptr) {
    ESP_LOGW(TAG, "publish_log: no lock_log sensor configured");
    return;
  }
  if (!logBaseline) {
    if (logPage >= 0) {
      logPublishPages = true;  // the first read is running: publish it when it is complete
    } else {
      requestLog();
    }
    return;
  }
  logPublishNext = 0;  // (re)start; one page per watchdog tick (see publishNextLogPage)
}

// Reads all pages, page 0 first (like the app). A read asked for while one runs follows it.
void EqivaKeyBle::startLogRead(bool publishPages, bool sendNow) {
  if (logPage >= 0) {
    logReadAgain = true;
    logReadAgainPublish = logReadAgainPublish || publishPages;
    ESP_LOGD(TAG, "Log read running, another one follows");
    return;
  }
  logPage = 0;
  logVerifying = false;
  logPageSent = false;
  logPageAsked = false;
  logPageRetries = 0;
  logRestarts = 0;
  logFirstPageCount = 0;
  logRead.clear();
  logPublishPages = publishPages;
  logActivityAt = millis();
  if (sendNow) {
    sendLogPage();
  } else {
    scheduleRefresh(REFRESH_LOG);  // after a movement: ADMIN_REFRESH_DELAY_MS for the lock to write its entry
  }
}

void EqivaKeyBle::sendLogPage() {
  // Held back like requestUserProgram() (behind a pending message and a running program write) and
  // behind other due admin reads, e.g. the read-back of a write: runRefresh() serves them first.
  if (currentMsg != nullptr || !programWrites.empty() ||
      (programAwaitingAnswer && millis() - programSentAt < PROGRAM_ANSWER_TIMEOUT_MS) ||
      (refreshDue & ~REFRESH_LOG) != 0) {
    ESP_LOGD(TAG, "Log page %d request queued", logPage);
    scheduleRefresh(REFRESH_LOG);
    return;
  }
  ESP_LOGD(TAG, "Requesting log page %d%s", logPage, logVerifying ? " (check)" : "");
  logPageSent = true;
  logPageAsked = true;
  logPageSentAt = millis();
  // Without a session sendAdmin() retains it: the reconnect / renegotiation sends it.
  sendAdmin(new eQ3Message::RawMessage((char) 0x98, std::string(1, (char) logPage)));
}

void EqivaKeyBle::handleLogPage(const std::string &payload) {
  int page = -1;
  std::vector<eq3admin::LogEntry> entries;
  bool end = false;
  if (!eq3admin::parseLogPage(payload, page, entries, end)) {
    ESP_LOGW(TAG, "Log message too short (len: %zu)", payload.size());
    return;
  }
  // Only an answer to a request of this read for this page (also a late one after a held-back retry);
  // a late duplicate of an earlier read must not start the next read early.
  if (logPage < 0 || !logPageAsked || page != logPage) {
    ESP_LOGD(TAG, "Log page %d not expected, ignored", page);
    return;
  }
  logPageSent = false;
  logPageAsked = false;  // the next request (next page or the check) is a new one
  logPageRetries = 0;
  logActivityAt = millis();
  if (logVerifying) {
    if (eq3admin::logFirstPageUnchanged(logRead, logFirstPageCount, entries)) {
      finishLogRead();
    } else if (logRestarts < LOG_MAX_RESTARTS) {
      ESP_LOGD(TAG, "Log changed while it was read, reading again");
      const bool publishPages = logPublishPages;
      const uint8_t restarts = logRestarts + 1;
      logPage = -1;
      startLogRead(publishPages, true);
      logRestarts = restarts;
    } else {
      dropLogRead("the log kept changing while it was read");
    }
    return;
  }
  end = end || page >= eq3admin::LOG_MAX_PAGE;
  ESP_LOGD(TAG, "Log page %d: %u entries%s", page, (unsigned) entries.size(), end ? ", end of log" : "");
  if (page == 0) {
    logFirstPageCount = (uint8_t) entries.size();
  }
  logRead.insert(logRead.end(), entries.begin(), entries.end());
  if (!end) {
    logPage = (int8_t) (page + 1);
    sendLogPage();
  } else if (page == 0) {
    finishLogRead();  // one message: nothing can shift
  } else {
    logVerifying = true;  // page 0 again: unchanged -> no entry was written during the read
    logPage = 0;
    sendLogPage();
  }
}

void EqivaKeyBle::finishLogRead() {
  refreshDue &= ~REFRESH_LOG;  // a leftover request of this read must not start another one
  const bool newestFirst = eq3admin::logNewestFirst(logRead);
  std::vector<eq3admin::LogEntry> fresh;
  if (logBaseline) {
    fresh = eq3admin::newLogEntries(logKnown, logRead);
    if (newestFirst) {
      std::reverse(fresh.begin(), fresh.end());  // report the oldest new entry first
    }
    ESP_LOGI(TAG, "Log read: %u entries, %u new", (unsigned) logRead.size(), (unsigned) fresh.size());
  } else {
    ESP_LOGI(TAG, "Log read: %u entries (baseline, %s)", (unsigned) logRead.size(),
             newestFirst ? "newest first" : "oldest first");
  }
  logKnown.swap(logRead);
  logRead.clear();
  logBaseline = true;
  logPage = -1;
  logVerifying = false;
  logPageSent = false;
  logDropRetries = 0;
  logRetryDue = false;
  logRetryPublish = false;
  if (this->lock_log_sensor_ != nullptr && (logPublishPages || logPublishNext >= 0)) {
    logPublishNext = 0;  // asked for, or a publish of the previous read was still running: start over
  }
  if (this->last_log_entry_sensor_ != nullptr) {
    const std::string newest = logKnown.empty() ? std::string("none")
                                                : eq3admin::formatLogEntryText(newestFirst ? logKnown.front() : logKnown.back(),
                                                                               users, eq3admin::MAX_USERS);
    if (fresh.empty()) {
      publishIfChanged(this->last_log_entry_sensor_, newest);
    } else {
      publish(this->last_log_entry_sensor_, newest);  // also when the new entry reads like the previous one
    }
  }
  for (const eq3admin::LogEntry &e : fresh) {
    ESP_LOGI(TAG, "New log entry: %s", eq3admin::formatLogEntryText(e, users, eq3admin::MAX_USERS).c_str());
    logEntryCallback.call(eq3admin::logUser(e), eq3admin::logName(e, users, eq3admin::MAX_USERS),
                          eq3admin::logSource(e), eq3admin::logAction(e), eq3admin::logResult(e), eq3admin::logTime(e));
  }
  if (logReadAgain) {
    const bool publishPages = logReadAgainPublish;
    logReadAgain = false;
    logReadAgainPublish = false;
    startLogRead(publishPages, false);
  }
}

void EqivaKeyBle::dropLogRead(const char *why) {
  ESP_LOGW(TAG, "Log read dropped at page %d: %s (the next read catches up)", logPage, why);
  refreshDue &= ~REFRESH_LOG;  // a leftover request of this read must not start another one
  if (currentMsg != nullptr && currentMsg->id == (char) 0x98) {
    delete currentMsg;  // still retained for a reconnect: would keep Eco connecting
    currentMsg = nullptr;
  }
  logPage = -1;
  logVerifying = false;
  logPageSent = false;
  logRead.clear();
  if (logReadAgain) {  // a request_log that arrived meanwhile is not lost
    const bool publishPages = logReadAgainPublish || logPublishPages;
    logReadAgain = false;
    logReadAgainPublish = false;
    startLogRead(publishPages, false);
  } else if (logAutoRead && logDropRetries < LOG_DROP_RETRIES) {
    // Without a baseline the next read would report nothing; a later movement could be hours away.
    logDropRetries++;
    logRetryDue = true;
    logRetryPublish = logRetryPublish || logPublishPages;  // a publish_log / request_log is not lost
    logDroppedAt = millis();
  }
}

// One lock_log page per watchdog tick: web_server keeps only the newest deferred state per entity.
void EqivaKeyBle::publishNextLogPage() {
  const size_t per = eq3admin::LOG_PAGE_ENTRIES;
  const size_t pages = logKnown.empty() ? 1 : (logKnown.size() + per - 1) / per;
  const size_t page = (size_t) logPublishNext;
  if (page >= pages) {
    logPublishNext = -1;
    return;
  }
  const size_t from = page * per;
  const size_t to = std::min(logKnown.size(), from + per);
  const std::vector<eq3admin::LogEntry> entries(logKnown.begin() + from, logKnown.begin() + to);
  const bool end = page + 1 == pages;
  publish(this->lock_log_sensor_, eq3admin::formatLogPage((int) page, entries, end));
  logPublishNext = end ? (int8_t) -1 : (int8_t) (page + 1);
}
#endif


}  // namespace eqiva_key_ble
}  // namespace esphome

#endif
