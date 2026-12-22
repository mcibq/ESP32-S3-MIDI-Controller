
#include "my_encoder.h"
#include "esp_log.h"
#include "screen.h"
#include "esp_timer.h"

static const char *TAG = "MyEncoder";


const MyEncoder::Pins MyEncoder::pins[ENCODER_COUNT] = {
    {GPIO_NUM_4,  GPIO_NUM_5,  GPIO_NUM_14},
    {GPIO_NUM_6,  GPIO_NUM_7,  GPIO_NUM_15},
    {GPIO_NUM_10, GPIO_NUM_11, GPIO_NUM_16},
    {GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_17}
};
const uint8_t MyEncoder::encoder_cc[ENCODER_COUNT] = {
        16, 17, 18, 19
    };
const uint8_t MyEncoder::button_notes[4] = {
    64, 65, 66, 67
};
esp_err_t MyEncoder::init()
{
    event_queue = xQueueCreate(32, sizeof(EncoderEvent));

    if (!event_queue) {
        return ESP_ERR_NO_MEM;
    }

    for (int i = 0; i < ENCODER_COUNT; i++)
    {
        rotary_encoder_config_t config =
            ROTARY_ENCODER_DEFAULT_CONFIG();

        config.pin_a = pins[i].clk;
        config.pin_b = pins[i].dt;
        config.pin_btn = pins[i].sw;

        config.btn_pressed_level = 0;
        config.enable_internal_pullup = true;

        config.callback = encoderCallback;
        config.callback_ctx = this;

        esp_err_t err = rotary_encoder_create(
            &config,
            &encoders[i]
        );

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Encoder %d init failed", i + 1);
            return err;
        }
    }

    ESP_LOGI(TAG, "Initialized 4 encoders");

    return ESP_OK;
}


void MyEncoder::encoderCallback(
    const rotary_encoder_event_t *event,
    void *ctx)
{
    auto *self = static_cast<MyEncoder *>(ctx);

    for (int i = 0; i < ENCODER_COUNT; i++)
    {
        if (event->sender == self->encoders[i])
        {
            self->handleCallback(event, i);
            break;
        }
    }
}

void MyEncoder::handleCallback(
    const rotary_encoder_event_t *event,
    int encoder_id)
{
    EncoderEvent data = {};

    data.encoder_id = encoder_id;
    data.value = event->diff;

    switch (event->type)
    {
        case RE_ET_CHANGED:
            data.type = EncoderEventType::ROTATED;
            data.value = sendValue(event->diff, encoder_id);
            break;

        case RE_ET_BTN_PRESSED:
            data.type = EncoderEventType::BUTTON_PRESSED;
            break;

        case RE_ET_BTN_RELEASED:
            data.type = EncoderEventType::BUTTON_RELEASED;
            break;

        default:
            return;
    }

    if (xQueueSend(event_queue, &data, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Encoder event queue full; encoder %d event dropped",
            encoder_id + 1);
    }
}


bool MyEncoder::getEvent(EncoderEvent &event, TickType_t timeout)
{
    if (!event_queue) {
        return false;
    }

    return xQueueReceive(event_queue, &event, timeout) == pdTRUE;
}

void MyEncoder::receiveFirstValue(uint8_t value, int encoder_id)
{
    
        cc_values[encoder_id] = value;
}

uint8_t MyEncoder::sendValue(int direction, int encoder_id)
{
    int64_t now_us = esp_timer_get_time();

    int64_t elapsed_us = last_detent_us[encoder_id] == 0
                             ? 999999
                             : now_us - last_detent_us[encoder_id];

    last_detent_us[encoder_id] = now_us;

    int step;

    if (elapsed_us > 200000)
    {
        step = 1; // Wolny obrót
    }
    else if (elapsed_us > 100000)
    {
        step = 2; // Szybszy obrót
    }
    else 
    {
        step = 3; // Szybki obrót
    }

    if (encoder_id < 0 || encoder_id >= ENCODER_COUNT) {
        ESP_LOGE(TAG, "Invalid encoder id %d", encoder_id);
        return 0;
    }

    int new_value = static_cast<int>(cc_values[encoder_id]) + direction * step;

    if (new_value > 127)
        new_value = 127;
    if (new_value < 0)
        new_value = 0;
    if (new_value != cc_values[encoder_id])
    {
        cc_values[encoder_id] = static_cast<uint8_t>(new_value);
        
    }
    return cc_values[encoder_id];
}

