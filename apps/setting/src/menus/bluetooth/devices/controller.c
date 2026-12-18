#include "menus/bluetooth/bluetooth.h"

/* Only these constant paths reach the asset loader, never a device name
 * or an address supplied by the adapter. NULL uses the Bluetooth icon. */
typedef struct
{
    const char *label, *icon;
    int priority;
} device_kind_t;

static const device_kind_t kinds[BT_TYPE_COUNT] = {
    [BT_KEYBOARD]   = {"键盘", "bluetooth/bt-keyboard.png", 0},
    [BT_MOUSE]      = {"鼠标", "bluetooth/bt-mouse.png", 1},
    [BT_HEADPHONES] = {"耳机", "bluetooth/bt-headphones.png", 2},
    [BT_HEADSET]    = {"耳麦", "bluetooth/bt-headset.png", 2},
    [BT_SPEAKER]    = {"音箱", "bluetooth/bt-speaker.png", 3},
    [BT_GAMEPAD]    = {"手柄", "bluetooth/bt-gamepad.png", 3},
    [BT_HID]        = {"HID 设备", "bluetooth/bt-hid.png", 3},
    [BT_WATCH]      = {"穿戴设备", "bluetooth/bt-watch.png", BT_UNCOMMON},
    [BT_SENSOR]     = {"传感器", "bluetooth/bt-sensor.png", BT_UNCOMMON},
    [BT_BEACON]     = {"信标", "bluetooth/bt-beacon.png", BT_UNCOMMON},
    [BT_PHONE]      = {"手机", "bluetooth/bt-phone.png", BT_UNCOMMON},
    [BT_LAPTOP]     = {"电脑", "bluetooth/bt-laptop.png", BT_UNCOMMON},
    [BT_PRINTER]    = {"打印机", "bluetooth/bt-printer.png", BT_UNCOMMON},
    [BT_REMOTE]     = {"遥控器", "bluetooth/bt-remote.png", BT_UNCOMMON},
    [BT_TABLET]     = {"平板", "bluetooth/bt-tablet.png", BT_UNCOMMON},
    [BT_MICROPHONE] = {"麦克风", "bluetooth/bt-mic.png", BT_UNCOMMON},
    [BT_TV]         = {"电视", "bluetooth/bt-tv.png", BT_UNCOMMON},
    [BT_CAMERA]     = {"相机", "bluetooth/bt-camera.png", BT_UNCOMMON},
    [BT_TRACKER]    = {"定位器", "bluetooth/bt-tracker.png", BT_UNCOMMON},
    [BT_OTHER]      = {"未知设备", NULL, BT_UNCOMMON},
};

static const device_kind_t * kind(bt_type_t type)
{
    if((unsigned)type >= BT_TYPE_COUNT || !kinds[type].label) return &kinds[BT_OTHER];
    return &kinds[type];
}

const char * bt_type_name(bt_type_t type)
{
    return kind(type)->label;
}

const char * bt_device_icon(bt_type_t type)
{
    return kind(type)->icon;
}

int bt_priority(bt_type_t type)
{
    return kind(type)->priority;
}

const char * bt_device_name(const bt_device_t * d)
{
    if(d->name && *d->name) return d->name;
    if(d->address && *d->address) return d->address;
    return bt_type_name(d->type);
}
