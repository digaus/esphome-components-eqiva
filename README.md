Big thanks to previous work done by:  [@MariusSchiffer](https://github.com/MariusSchiffer/esp32-keyble), [@tc-maxx](https://github.com/tc-maxx/esp32-keyble), [@lumokitho](https://github.com/lumokitho/esp32-keyble) and the original creator [@oyooyo](https://github.com/oyooyo/keyble)


# Example yaml:

```
esphome:
  name: esphome-eqiva-lock
  friendly_name: esphome-eqiva-lock

esp32:
  variant: ESP32S3
  board: seeed_xiao_esp32s3
  flash_size: 8MB
  framework:
    type: esp-idf
    sdkconfig_options:
      CONFIG_BOOTLOADER_WDT_TIME_MS: "60000"

# Enable logging
logger:
  hardware_uart: USB_SERIAL_JTAG

# Enable Home Assistant API
api:
  encryption:
    key: "44535345342523452354235dfasgfgdfatre="
        
web_server:
  port: 80
  version: 3
  local: true
  sorting_groups:
    - id: sorting_group_lock_mac
      name: "Lock Mac Address"
      sorting_weight: -10
    - id: sorting_group_lock_pair
      name: "Lock Pair"
      sorting_weight: -9
    - id: sorting_group_lock_connect
      name: "Lock Connect"
      sorting_weight: -8
    - id: sorting_group_lock_state
      name: "Lock State"
      sorting_weight: -7
    - id: sorting_group_lock_settings
      name: "Lock Settings"
      sorting_weight: -6

ota:
  - platform: esphome
    password: "12345678912324234234234432"
    
safe_mode:

wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password
  # output_power: 8.5
  # Enable fallback hotspot (captive portal) in case wifi connection fails
  ap:
    ssid: "Esphome-Eqiva-Lock"
    password: "12345678"
  # Activate scan only after wifi connect, see https://github.com/esphome/issues/issues/2941#issuecomment-1842369092
    on_connect:
    - esp32_ble_tracker.start_scan:
        continuous: true
    - eqiva_key_ble.connect:
        mac_address: !lambda 'return id(mac_address).state;' 
        user_id: !lambda 'return id(user_id).state;'
        user_key: !lambda 'return id(user_key).state;'

  on_disconnect:
    - esp32_ble_tracker.stop_scan:


captive_portal:

external_components:
  - source: github://digaus/esphome-components-eqiva

esp32_ble_tracker:
  id: ble_tracker
  scan_parameters:
    window: 300ms
    continuous: false

# used for discovering the lock and get the mac_address, check logger for it
eqiva_ble:

eqiva_key_ble:
  id: key_ble
  # After a confirmed pairing: keep MAC, user id and user key for the next connects.
  on_pair_success:
    - text.set: {id: mac_address, value: !lambda 'return mac;'}
    - number.set: {id: user_id, value: !lambda 'return user_id;'}
    - text.set: {id: user_key, value: !lambda 'return user_key;'}

time:
  - platform: sntp
    id: sntptime
    # ...
    on_time:
      # Every 3 minutes
      - seconds: 0
        minutes: /3
        then:
          - eqiva_key_ble.status:


button:
  - platform: template
    id: ble_settings
    name: Connect
    web_server:
      sorting_weight: -1
      sorting_group_id: sorting_group_lock_connect
    icon: "mdi:access-point-check"
    on_press:
      - eqiva_key_ble.connect:
          mac_address: !lambda 'return id(mac_address).state;' 
          user_id: !lambda 'return id(user_id).state;'
          user_key: !lambda 'return id(user_key).state;'
  - platform: template
    id: ble_disconnect
    name: Disconnect
    web_server:
      sorting_weight: -1
      sorting_group_id: sorting_group_lock_connect
    icon: "mdi:access-point-off"
    on_press:
      - eqiva_key_ble.disconnect:
  - platform: template
    id: ble_pair
    name: Pair
    web_server:
      sorting_weight: -1
      sorting_group_id: sorting_group_lock_pair
    icon: "mdi:access-point-plus"
    on_press:
      - eqiva_key_ble.pair:
          card_key: !lambda 'return id(card_key).state;'   # the lock MAC is taken from the card key


  - platform: template
    id: lock_settings
    web_server:
      sorting_weight: -1
      sorting_group_id: sorting_group_lock_settings
    name: Save
    icon: "mdi:check-underline"
    on_press:
      - eqiva_key_ble.settings:
          turn_left: !lambda 'return id(direction).current_option() == "Left";' 
          key_horizontal: !lambda 'return id(position).current_option() == "Horizontal";'
          lock_turns: !lambda 'return atoi(id(turns).current_option().c_str());'


text:
  - platform: template
    icon: "mdi:info"
    mode: text
    name: User Key
    web_server:
      sorting_group_id: sorting_group_lock_connect
    id: user_key
    optimistic: true
    restore_value: true
  - platform: template
    icon: "mdi:info"
    mode: text
    name: Mac Address
    web_server:
      sorting_group_id: sorting_group_lock_mac
    id: mac_address
    optimistic: true
    restore_value: true
  - platform: template
    icon: "mdi:info"
    mode: text
    name: Pairing Card Key
    web_server:
      sorting_group_id: sorting_group_lock_pair
    id: card_key
    optimistic: true
                  
number:
  - platform: template
    icon: "mdi:info"
    mode: box
    name: User ID
    web_server:
      sorting_group_id: sorting_group_lock_connect
    id: user_id
    max_value: 7
    min_value: 0
    step: 1
    optimistic: true
    restore_value: true
  
select:
  - platform: template
    icon: "mdi:info"
    name: Close Direction
    web_server:
      sorting_group_id: sorting_group_lock_settings
    id: direction
    options:
     - "Left"
     - "Right"
    optimistic: true
  - platform: template
    icon: "mdi:info"
    name: Key Position
    web_server:
      sorting_group_id: sorting_group_lock_settings
    id: position
    options:
     - "Vertical"
     - "Horizontal"
    optimistic: true
  - platform: template
    icon: "mdi:info"
    name: Turns
    web_server:
      sorting_group_id: sorting_group_lock_settings
    id: turns
    options:
     - "1"
     - "2"
     - "3"
     - "4"
    optimistic: true


text_sensor:
  - platform: eqiva_key_ble
    mac_address:
      icon: "mdi:info"
      name: "Mac Address"
      web_server:
        sorting_group_id: sorting_group_lock_state
    lock_status:
      icon: "mdi:info"
      id: lock_state
      name: "Lock State"
      web_server:
        sorting_group_id: sorting_group_lock_state
    low_battery:
      name: "Low Battery"
      web_server:
        sorting_group_id: sorting_group_lock_state
    lock_ble_state:
      name: "Lock BLE State"
      icon: mdi:bluetooth-settings
      web_server:
        sorting_group_id: sorting_group_lock_state
    user_id:
      icon: "mdi:info"
      name: "Current User ID"
      web_server:
        sorting_group_id: sorting_group_lock_state
    user_key:
      icon: "mdi:info"
      name: "Current User Key"
      web_server:
        sorting_group_id: sorting_group_lock_state
  
lock:
  - platform: template
    icon: "mdi:lock"
    web_server:
          sorting_group_id: sorting_group_lock_state
    name: "Lock"
    lambda: |-
      if (id(lock_state).state == "LOCKED") {
        return LOCK_STATE_LOCKED;
      } else if (id(lock_state).state == "UNLOCKED" || id(lock_state).state == "OPENED") {
        return LOCK_STATE_UNLOCKED;
      } else if(id(lock_state).state == "MOVING") {
        return {};
      } else if (id(lock_state).state == "UNKNOWN") {
        return LOCK_STATE_JAMMED;
      } 
      return LOCK_STATE_LOCKED;
    lock_action:
      - eqiva_key_ble.lock:
    unlock_action:
      - eqiva_key_ble.unlock:
    open_action:
      - eqiva_key_ble.open:
 

sensor:
  - platform: internal_temperature
    name: "Internal Temperature"
    icon: mdi:thermometer
  - platform: uptime
    name: Uptime Sensor

  
```



# Initial Pairing:
Please do previous steps first!

For connecting and controlling a lock we need the mac_address, the user_id and the user_key.
The user_id and user_key can only be retrieved while pairing, for which we need the card_key (the content of the QR code
on the key card: `M` + 12 hex digits lock MAC + `K` + 32 hex digits key). Pairing takes the lock MAC from the card key.

1. Start pairing on the lock (hold open button for 5 seconds)
2. Enter card_key (scan the QR code of the card and copy the result) in the input
3. Press Pair Button on UI
4. ESP pairs; `on_pair_success` (see above) stores mac_address, user_id and user_key for the next connects.
   Without `on_pair_success`: copy the values shown by the Mac Address, user_id and user_key text sensors to the
   respective inputs. If a pairing fails, press Connect to continue with the stored lock.

Configs from before this version that pass `mac_address:` to `eqiva_key_ble.pair` keep working: the option is
deprecated (warning at validation) and only used when the card key contains no MAC; the card's MAC takes precedence
over it.
