#include "joystick.h"
#include "screen.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "Joystick";

esp_err_t Joystick::init()
{
    event_queue = xQueueCreate(32, sizeof(JoystickEvent));

    if (!event_queue) {
        return ESP_ERR_NO_MEM;
    }

    // ADC1 initialization
    adc_oneshot_unit_init_cfg_t unit_config = {};
    unit_config.unit_id = ADC_UNIT_1;

    esp_err_t err = adc_oneshot_new_unit(
        &unit_config,
        &adc_handle
    );

    if (err != ESP_OK)
        return err;

    // ADC channel configuration
    adc_oneshot_chan_cfg_t channel_config = {};
    channel_config.bitwidth = ADC_BITWIDTH_12;
    channel_config.atten = ADC_ATTEN_DB_12;

    err = adc_oneshot_config_channel(
        adc_handle,
        ADC_CHANNEL_1,  // GPIO2 - VRX
        &channel_config
    );

    if (err != ESP_OK)
        return err;

    err = adc_oneshot_config_channel(
        adc_handle,
        ADC_CHANNEL_0,  // GPIO1 - VRY
        &channel_config
    );

    if (err != ESP_OK)
        return err;

    // Joystick button
    gpio_config_t io_config = {};
    io_config.pin_bit_mask = (1ULL << PIN_SW);
    io_config.mode = GPIO_MODE_INPUT;
    io_config.pull_up_en = GPIO_PULLUP_ENABLE;
    io_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_config.intr_type = GPIO_INTR_DISABLE;

    err = gpio_config(&io_config);

    if (err != ESP_OK)
        return err;

    button_state = (gpio_get_level((gpio_num_t)PIN_SW) == 0);
    button_candidate = button_state;

    readADC();

    return ESP_OK;
}

void Joystick::readADC()
{
    adc_oneshot_read(
        adc_handle,
        ADC_CHANNEL_1,
        &raw_x
    );

    adc_oneshot_read(
        adc_handle,
        ADC_CHANNEL_0,
        &raw_y
    );

    if (!filter_initialized)
    {
        filtered_x = raw_x;
        filtered_y = raw_y;
        filter_initialized = true;
        return;
    }

    // ADC smoothing
    filtered_x = (filtered_x * 3 + raw_x) / 4;
    filtered_y = (filtered_y * 3 + raw_y) / 4;
}


void Joystick::updateButton()
{
    bool current_button =
        (gpio_get_level((gpio_num_t)PIN_SW) == 0);

    int64_t now = esp_timer_get_time() / 1000;

    if (current_button != button_candidate)
    {
        button_candidate = current_button;
        button_change_time = now;
    }

    if ((now - button_change_time) >= DEBOUNCE_MS)
    {
        if (button_state != button_candidate)
        {
            button_state = button_candidate;

            JoystickEvent event{};
            event.type = button_state
                ? JoystickEventType::BUTTON_PRESSED
                : JoystickEventType::BUTTON_RELEASED;

            event.x = getX();
            event.y = getY();
            event.pitchBend = getPitchBend();

            ESP_LOGI(TAG, "Joystick button %s (GPIO %d)",
                button_state ? "pressed" : "released",
                gpio_get_level((gpio_num_t)PIN_SW));

            if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
                ESP_LOGW(TAG, "Joystick event queue full; button event dropped");
            }
        }
    }
}


void Joystick::update()
{
    readADC();

    updateButton();

    int x = getX();
    int y = getY();

    if (last_event_x < 0)
    {
        last_event_x = x;
        last_event_y = y;
        return;
    }

    bool y_entered_deadzone =
        abs(y - CENTER_Y) <= DEADZONE &&
        abs(last_event_y - CENTER_Y) > DEADZONE;

    bool axis_changed =
        y_entered_deadzone ||
        abs(x - last_event_x) >= CHANGE_THRESHOLD ||
        abs(y - last_event_y) >= CHANGE_THRESHOLD;
    bool x_changed = abs(x - last_event_x) >= CHANGE_THRESHOLD;
    bool y_changed = abs(y - last_event_y) >= CHANGE_THRESHOLD;

    if (axis_changed)
    {
        axis_change_samples++;
        if (axis_change_samples < CHANGE_CONFIRM_SAMPLES) {
            return;
        }

        JoystickEvent event{};
        if (x_changed) {
            event.type = JoystickEventType::XAXIS_CHANGED;
        }
        else if (y_changed) {
            event.type = JoystickEventType::YAXIS_CHANGED;
        } else {
            // This should not happen, but just in case
            return;
        }
        event.x = x;
        event.y = y;
        event.pitchBend = getPitchBend();
        event.xCC = getJoystickX();
        last_event_x = x;
        last_event_y = y;
        axis_change_samples = 0;

        if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
            ESP_LOGW(TAG, "Joystick event queue full; axis event dropped");
        }
    } else {
        axis_change_samples = 0;
    }
}


int Joystick::getX() const
{
    // Invert X axis
    return 4095 - filtered_x;
}

int Joystick::getY() const
{
    // Invert Y axis
    return 4095 - filtered_y;
}

int Joystick::applyDeadzone(int value)
{
    if (value >= -DEADZONE && value <= DEADZONE)
        return 0;

    return value;
}

int Joystick::getPitchBend() const
{
    int value = 4095 - filtered_y - CENTER_Y;

    if (value >= -DEADZONE && value <= DEADZONE)
        return 8192;

    if (value < 0)
    {
        int result = (value + CENTER_Y) * 8192 /
                     (CENTER_Y - DEADZONE);

        return (result < 0) ? 0 : result;
    }

    int result = 8192 +
        (value - DEADZONE) * 8191 /
        (4095 - CENTER_Y - DEADZONE);

    return (result > 16383) ? 16383 : result;
}

uint8_t Joystick::getJoystickX() const
{
    const int delta = 4095 - filtered_x - CENTER_X;

    if (abs(delta) <= DEADZONE)
        return 64;

    if (delta < 0)
        return static_cast<uint8_t>(
            64 - ((-delta - DEADZONE) * 64) /
                     (CENTER_X - DEADZONE));

    return static_cast<uint8_t>(
        64 + ((delta - DEADZONE) * 63) /
                 (4095 - CENTER_X - DEADZONE));
}


bool Joystick::isPressed() const
{
    return button_state;
}

bool Joystick::wasPressed()
{
    bool event = button_event;
    button_event = false;

    return event;
}

bool Joystick::getEvent(JoystickEvent &event)
{
    return event_queue != nullptr &&
        xQueueReceive(event_queue, &event, 0) == pdTRUE;
}


