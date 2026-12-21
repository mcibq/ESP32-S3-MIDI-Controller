#include "button.h"
#include "screen.h"
#include "esp_log.h"
#include "esp_timer.h"

#define BUTTON_DEBOUNCE_US 10000LL  // 10 ms - filtracja drgan stykow

static const char *TAG = "Button";
/*//czerwony
60
//niebieski
61
//biały
62
//czarny
63
*/
const uint8_t Button::button_notes[4] = {
    60, 61, 62, 63
};

esp_err_t Button::init()
{
    event_queue = xQueueCreate(32, sizeof(ButtonEvent));

    if (!event_queue) {
        return ESP_ERR_NO_MEM;
    }
    uint64_t pin_mask = 0;

    for (int i = 0; i < 4; i++) {
        pin_mask |= (1ULL << button_gpio[i]);
    }

    // Buttons init
    gpio_config_t io_config = {};
    io_config.pin_bit_mask = pin_mask;
    io_config.mode = GPIO_MODE_INPUT;
    io_config.pull_up_en = GPIO_PULLUP_ENABLE;
    io_config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_config.intr_type = GPIO_INTR_DISABLE;

    esp_err_t err = gpio_config(&io_config);

    if (err != ESP_OK)
        return err;


    for (int i = 0; i < 4; i++) {
        button_init(&extra_buttons[i], button_gpio[i]);
    }   
    return ESP_OK;
}
void Button::button_init(button_t *btn, gpio_num_t pin)
{
    btn->pin = pin;
    btn->stable_state = gpio_get_level(pin);
    btn->last_raw = btn->stable_state;
    btn->last_change = esp_timer_get_time();
}
int Button::updateButton(button_t *btn)
{
    int raw = gpio_get_level(btn->pin);
    int64_t now = esp_timer_get_time();

    if (raw != btn->last_raw) {
        btn->last_raw = raw;
        btn->last_change = now;
        return 0;
    }

    if (raw != btn->stable_state &&
        (now - btn->last_change) >= BUTTON_DEBOUNCE_US) {
        btn->stable_state = raw;

        // Wejscie z pull-up: stan LOW oznacza wcisniecie.
        if (btn->stable_state == 0) {
            return 1;
        }

        return -1;
    }

    return 0;
}
void Button::update()
{
    for (int i = 0; i < 4; i++) {
        int pressed = updateButton(&extra_buttons[i]);
        if (pressed == 1) {
            ButtonEvent event{};
            event.type = ButtonEventType::BUTTON_PRESSED;
            event.button_id = i;

            if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
                ESP_LOGW(TAG, "Button event queue full; button %d event dropped", i);
            }
        }
        else if (pressed == -1) {
            ButtonEvent event{};
            event.type = ButtonEventType::BUTTON_RELEASED;
            event.button_id = i;

            if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
                ESP_LOGW(TAG, "Button event queue full; button %d event dropped", i);
            }
        }
        else {
            // No event
        }
    }
}
bool Button::getEvent(ButtonEvent &event)
{
    return event_queue != nullptr &&
        xQueueReceive(event_queue, &event, 0) == pdTRUE;
}
