/*
 * SPDX-License-Identifier: MIT
 *
 * レイヤーが変わったことを Raw HID (zzeneg/zmk-raw-hid) で PC に知らせる。
 * PC のウィジェット (monitorwidget のキーマップ表示) が、押したレイヤーキーに合わせて表示を切り替えるのに使う。
 *
 * キーボード → PC (32 バイトのレポート)
 *   [0] 0x6D ('m')  レイヤー通知であることを示す
 *   [1] 0x83        レイヤーの状態
 *   [2] いちばん上で有効なレイヤーの ID (ZMK Studio の get_keymap の Layer.id と同じ。並び順の番号ではない)
 *   [3..6] 有効なレイヤーのビット (ID ごと。リトルエンディアン)
 * PC → キーボード
 *   [0] 0x6D  [1] 6   今の状態を問い合わせる (つないだ直後に PC 側から送る)。上と同じレポートで答える
 *
 * HID の送信は待たされることがあるので、キー入力の処理を止めないよう低優先度のワークキューで行う。
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#include <raw_hid/events.h>
#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>
#include <zmk/workqueue.h>

#define MSG_MAGIC 0x6D
#define MSG_LAYER_QUERY 6
#define MSG_LAYER_STATE 0x83

static void send_work_cb(struct k_work *work) {
    uint8_t report[CONFIG_RAW_HID_REPORT_SIZE] = {MSG_MAGIC, MSG_LAYER_STATE};
    /* 既定のレイヤーは常に有効だが、state のビットは立たないので足す */
    uint32_t state = zmk_keymap_layer_state() | BIT(zmk_keymap_layer_default());

    /* highest_layer_active が返すのは並び順の番号なので、Studio と同じ ID に直す */
    report[2] = zmk_keymap_layer_index_to_id(zmk_keymap_highest_layer_active());
    report[3] = state & 0xFF;
    report[4] = (state >> 8) & 0xFF;
    report[5] = (state >> 16) & 0xFF;
    report[6] = (state >> 24) & 0xFF;
    raise_raw_hid_sent_event((struct raw_hid_sent_event){.data = report, .length = sizeof(report)});
}
static K_WORK_DEFINE(send_work, send_work_cb);

static int layer_report_listener(const zmk_event_t *eh) {
    const struct raw_hid_received_event *rh = as_raw_hid_received_event(eh);

    if (rh != NULL) {
        if (rh->length >= 2 && rh->data[0] == MSG_MAGIC && rh->data[1] == MSG_LAYER_QUERY) {
            k_work_submit_to_queue(zmk_workqueue_lowprio_work_q(), &send_work);
        }
        return ZMK_EV_EVENT_BUBBLE;
    }
    if (as_zmk_layer_state_changed(eh) != NULL) {
        k_work_submit_to_queue(zmk_workqueue_lowprio_work_q(), &send_work);
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(roba_layer_report, layer_report_listener);
ZMK_SUBSCRIPTION(roba_layer_report, zmk_layer_state_changed);
ZMK_SUBSCRIPTION(roba_layer_report, raw_hid_received_event);
