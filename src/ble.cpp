#include "ble.hpp"

#include <atomic>
#include <limits>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#include "scale/protocol.hpp"

namespace scale::ble {
namespace {

constexpr auto no_weight = std::numeric_limits<std::int32_t>::min();
constexpr int no_link = -1;
constexpr int address_pending = -1;
constexpr int address_failed = -2;
constexpr unsigned advertising_failure_limit = 5;
ble_uuid16_t weight_service = BLE_UUID16_INIT(protocol::weight_service);
ble_uuid16_t weight_char = BLE_UUID16_INIT(protocol::weight_characteristic);
ble_uuid16_t battery_service = BLE_UUID16_INIT(protocol::battery_service);
ble_uuid16_t battery_char = BLE_UUID16_INIT(protocol::battery_characteristic);
std::uint16_t weight_value_handle;
ble_gatt_chr_def weight_characteristics[2]{};
ble_gatt_chr_def battery_characteristics[2]{};
#ifdef SCALE_DECENT
constexpr auto& device_name = decent::name;
ble_gatt_svc_def services[4]{};
ble_uuid16_t decent_service = BLE_UUID16_INIT(0xfff0);
ble_uuid16_t decent_rx = BLE_UUID16_INIT(0x36f5);
ble_uuid16_t decent_tx = BLE_UUID16_INIT(0xfff4);
ble_gatt_chr_def decent_chars[3]{};
std::uint16_t tx_handle;
portMUX_TYPE session_lock = portMUX_INITIALIZER_UNLOCKED;
decent::Session session;
#else
constexpr auto& device_name = protocol::device_name;
ble_gatt_svc_def services[3]{};
#endif
std::atomic<std::int32_t> published{no_weight};
std::atomic<int> battery_percent{-1};
std::atomic<int> connection{no_link};
std::atomic<int> address_type{address_pending};
bool started = false;
unsigned advertising_failures = 0;

int read_weight(std::uint16_t, std::uint16_t, ble_gatt_access_ctxt* ctx, void*) {
    const auto value = published.load();
    if (value == no_weight) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    const auto payload = protocol::encode_weight(value);
    return os_mbuf_append(ctx->om, payload.data(), payload.size()) == 0
        ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

int read_battery(std::uint16_t, std::uint16_t, ble_gatt_access_ctxt* ctx, void*) {
    const int percent = battery_percent.load();
    if (percent < 0) {
        return 0;
    }
    const auto payload = static_cast<std::uint8_t>(percent);
    return os_mbuf_append(ctx->om, &payload, 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

void change_link(int link) {
#ifdef SCALE_DECENT
    portENTER_CRITICAL(&session_lock);
    session = {};
    if (link != no_link) session.connect();
    connection.store(link);
    portEXIT_CRITICAL(&session_lock);
#else
    connection.store(link);
#endif
}

#ifdef SCALE_DECENT
int receive_command(std::uint16_t link, std::uint16_t, ble_gatt_access_ctxt* ctx, void*) {
    decent::Packet packet{};
    if (ctx->op != BLE_GATT_ACCESS_OP_WRITE_CHR ||
        OS_MBUF_PKTLEN(ctx->om) != packet.size() ||
        ble_hs_mbuf_to_flat(ctx->om, packet.data(), packet.size(), nullptr) != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    if (!decent::valid(packet)) return BLE_ATT_ERR_UNLIKELY;
    portENTER_CRITICAL(&session_lock);
    const bool queued = connection.load() == link && session.enqueue(packet);
    portEXIT_CRITICAL(&session_lock);
    return queued ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

int notify_only(std::uint16_t, std::uint16_t, ble_gatt_access_ctxt*, void*) {
    return BLE_ATT_ERR_READ_NOT_PERMITTED;
}

bool send_packet(int link, const decent::Packet& packet) {
    if (connection.load() != link) return false;
    auto* mbuf = ble_hs_mbuf_from_flat(packet.data(), packet.size());
    if (!mbuf || ble_gatts_notify_custom(link, tx_handle, mbuf) != 0) {
        ESP_LOGW("scale-ble", "Dropped Decent notification");
        return false;
    }
    return true;
}
#endif

int gap(ble_gap_event* event, void*) {
#ifdef SCALE_DECENT
    if (event->type == BLE_GAP_EVENT_SUBSCRIBE && event->subscribe.attr_handle == tx_handle) {
        portENTER_CRITICAL(&session_lock);
        if (connection.load() == event->subscribe.conn_handle) {
            session.subscribe(event->subscribe.cur_notify);
        }
        portEXIT_CRITICAL(&session_lock);
        ESP_LOGI("scale-ble", "Decent subscription %d", event->subscribe.cur_notify);
    }
#endif
    if (event->type == BLE_GAP_EVENT_CONNECT && event->connect.status == 0) {
        change_link(event->connect.conn_handle);
        ESP_LOGI("scale-ble", "Client connected");
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT) {
        change_link(no_link);
        ESP_LOGI("scale-ble", "Client disconnected (%d)", event->disconnect.reason);
    }
    return 0;
}

void on_reset(int reason) {
    change_link(no_link);
    address_type.store(address_pending);
    ESP_LOGW("scale-ble", "Host reset (%d)", reason);
}

void on_sync() {
    std::uint8_t type = 0;
    if (ble_hs_util_ensure_addr(0) == 0 && ble_hs_id_infer_auto(0, &type) == 0) {
        address_type.store(type);
    } else {
        address_type.store(address_failed);
        ESP_LOGE("scale-ble", "Could not select a BLE address");
    }
}

void host_task(void*) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}

int start_advertising(std::uint8_t type) {
    ble_uuid16_t uuids[] = {
#ifdef SCALE_DECENT
        decent_service,
#endif
        weight_service, battery_service
    };
    ble_hs_adv_fields fields{};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = reinterpret_cast<const std::uint8_t*>(device_name);
    fields.name_len = sizeof(device_name) - 1;
    fields.name_is_complete = 1;
    fields.uuids16 = uuids;
    fields.num_uuids16 = sizeof(uuids) / sizeof(uuids[0]);
    fields.uuids16_is_complete = 1;
    const int result = ble_gap_adv_set_fields(&fields);
    if (result != 0) {
        return result;
    }

    ble_gap_adv_params parameters{};
    parameters.conn_mode = BLE_GAP_CONN_MODE_UND;
    parameters.disc_mode = BLE_GAP_DISC_MODE_GEN;
    parameters.itvl_min = 800;
    parameters.itvl_max = 800;
    return ble_gap_adv_start(type, nullptr, BLE_HS_FOREVER, &parameters, gap, nullptr);
}

} // namespace

#ifdef SCALE_DECENT
decent::Update update_decent(std::uint32_t now, std::optional<std::int32_t> weight, bool stable,
                             bool fresh, std::optional<int> battery, decent::Taps taps) {
    portENTER_CRITICAL(&session_lock);
    const int link = connection.load();
    auto out = session.poll(now, weight.has_value(), fresh, battery, taps);
    portEXIT_CRITICAL(&session_lock);
    if (link == no_link) return out;
    if (out.events.circle) send_packet(link, decent::button(decent::Key::circle, decent::Action::tap));
    if (out.events.square) send_packet(link, decent::button(decent::Key::square, decent::Action::tap));
    if (out.tare_ack) send_packet(link, *out.tare_ack);
    if (out.status) send_packet(link, *out.status);
    if (out.send_weight) {
        const auto packet = decent::weight(weight, stable);
        out.send_weight = packet && send_packet(link, *packet);
    }
    return out;
}
#endif

bool initialize() {
    // Keep connection and error diagnostics without a serial line per notification.
    esp_log_level_set("NimBLE", ESP_LOG_WARN);
    if (nimble_port_init() != ESP_OK) {
        return false;
    }
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;

    weight_characteristics[0].uuid = &weight_char.u;
    weight_characteristics[0].access_cb = read_weight;
    weight_characteristics[0].flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY;
    weight_characteristics[0].val_handle = &weight_value_handle;
    battery_characteristics[0].uuid = &battery_char.u;
    battery_characteristics[0].access_cb = read_battery;
    battery_characteristics[0].flags = BLE_GATT_CHR_F_READ;
    services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    services[0].uuid = &weight_service.u;
    services[0].characteristics = weight_characteristics;
    services[1].type = BLE_GATT_SVC_TYPE_PRIMARY;
    services[1].uuid = &battery_service.u;
    services[1].characteristics = battery_characteristics;
#ifdef SCALE_DECENT
    decent_chars[0].uuid = &decent_rx.u;
    decent_chars[0].access_cb = receive_command;
    decent_chars[0].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP;
    decent_chars[1].uuid = &decent_tx.u;
    decent_chars[1].access_cb = notify_only;
    decent_chars[1].flags = BLE_GATT_CHR_F_NOTIFY;
    decent_chars[1].val_handle = &tx_handle;
    services[2].type = BLE_GATT_SVC_TYPE_PRIMARY;
    services[2].uuid = &decent_service.u;
    services[2].characteristics = decent_chars;
#endif
    if (ble_svc_gap_device_name_set(device_name) != 0 ||
        ble_gatts_count_cfg(services) != 0 || ble_gatts_add_svcs(services) != 0) {
        return false;
    }
    nimble_port_freertos_init(host_task);
    started = true;
    return true;
}

bool connected() {
    return published.load() != no_weight && connection.load() != no_link;
}

Status status() {
    if (connected()) {
        return Status::connected;
    }
    const auto type = address_type.load();
    if (type >= 0 && ble_gap_adv_active()) {
        return Status::advertising;
    }
    return !started || type == address_failed || advertising_failures >= advertising_failure_limit
        ? Status::error : Status::inactive;
}

bool service(std::optional<std::int32_t> hundredths, std::optional<int> battery, bool notify) {
    if (!started) {
        return false;
    }
    published.store(hundredths.value_or(no_weight));
    if (battery) {
        battery_percent.store(*battery);
    }
    const int type = address_type.load();
    if (type < 0) {
        advertising_failures = 0;
        return false;
    }
    const int link = connection.load();
    if (!hundredths) {
        advertising_failures = 0;
        if (ble_gap_adv_active()) {
            ble_gap_adv_stop();
        }
        if (link != no_link) {
            ble_gap_terminate(link, BLE_ERR_REM_USER_CONN_TERM);
        }
    } else if (link != no_link) {
        advertising_failures = 0;
        if (notify) {
            ble_gatts_chr_updated(weight_value_handle);
            return true;
        }
    } else if (!ble_gap_adv_active()) {
        const auto result = start_advertising(static_cast<std::uint8_t>(type));
        if (result == 0) {
            advertising_failures = 0;
            ESP_LOGI("scale-ble", "Advertising %s", device_name);
        } else if (advertising_failures < advertising_failure_limit) {
            ++advertising_failures;
            if (advertising_failures == advertising_failure_limit) {
                ESP_LOGW("scale-ble", "Could not start advertising (%d)", result);
            }
        }
    } else {
        advertising_failures = 0;
    }
    return false;
}

void quiesce() {
    service(std::nullopt, std::nullopt, false);
}

} // namespace scale::ble
