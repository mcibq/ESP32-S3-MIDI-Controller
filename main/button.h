#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "screen_event.h"
#include "driver/gpio.h"
class Button
{
public:
    esp_err_t init();
    void update();
    bool getEvent(ButtonEvent &event);
    static const uint8_t button_notes[4];
    
private:
    typedef struct
    {
        gpio_num_t pin;
        int stable_state;
        int last_raw;
        int64_t last_change;
    } button_t;
    void button_init(button_t *btn, gpio_num_t pin);
    int updateButton(button_t *btn);
    
    // Additional buttons
    const gpio_num_t button_gpio[4] = {
        GPIO_NUM_18, GPIO_NUM_21,
        GPIO_NUM_38, GPIO_NUM_39};

    button_t extra_buttons[4];
    QueueHandle_t event_queue = nullptr;


    
};