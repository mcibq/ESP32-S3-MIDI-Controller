#pragma once

#include "encoder.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "screen_event.h"
#define INITIAL_VALUE 64
//class Screen;

class MyEncoder
{
public:
    static constexpr int ENCODER_COUNT = 4;

    esp_err_t init();

    bool getEvent(EncoderEvent &event, TickType_t timeout = 0);
    //void setScreen(Screen *screen);
    uint8_t sendValue(int direction, int encoder_id);
    // MIDI CC controllers
    static const uint8_t encoder_cc[ENCODER_COUNT];
    static const uint8_t button_notes[4];
    void receiveFirstValue(uint8_t value, int encoder_id);
private:
    struct Pins {
        gpio_num_t clk;
        gpio_num_t dt;
        gpio_num_t sw;
    };

    static const Pins pins[ENCODER_COUNT];

    rotary_encoder_handle_t encoders[ENCODER_COUNT] = {};

    QueueHandle_t event_queue = nullptr;

    static void encoderCallback(
        const rotary_encoder_event_t *event,
        void *ctx
    );

    void handleCallback(
        const rotary_encoder_event_t *event,
        int encoder_id
    );
    uint8_t cc_values[ENCODER_COUNT] = {
        INITIAL_VALUE,
        INITIAL_VALUE,
        INITIAL_VALUE,
        INITIAL_VALUE
    };
    int64_t last_detent_us[ENCODER_COUNT] = {0,0,0,0};

   

};