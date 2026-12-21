
#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "screen_event.h"


    
class Joystick
{
public:
    //Joystick();
    /*enum class JoystickEventType
    {        
        AXIS_CHANGED,
        BUTTON_PRESSED,
        BUTTON_RELEASED
    };
    struct JoystickEvent
    {
        JoystickEventType type;

        int x = 0;
        int y = 0;
        int pitchBend = 8192;
    };*/

    
    esp_err_t init();
    void update();

    int getX() const;
    int getY() const;
    int getPitchBend() const;
    uint8_t getJoystickX() const;
    bool isPressed() const;
    bool wasPressed();
    //void setScreen(Screen *screen);
    
    

    bool getEvent(JoystickEvent &event);

private:
    void readADC();
    void updateButton();
    int applyDeadzone(int value);

    adc_oneshot_unit_handle_t adc_handle = nullptr;
    // fizycznie tak sa polaczone, ale jest zamiana programowa pinow 1->2 2->1 w joystick.cpp
    static constexpr int PIN_X = 1;
    static constexpr int PIN_Y = 2;
    static constexpr int PIN_SW = 40;
    // CENTER_X prawdopodobnie powinno byc 1940
    static constexpr int CENTER_X = 2130;
    static constexpr int CENTER_Y = 2140;
    static constexpr int DEADZONE = 100;

    static constexpr int DEBOUNCE_MS = 30;
    static constexpr int CHANGE_THRESHOLD = 30;
    static constexpr int CHANGE_CONFIRM_SAMPLES = 3;

    int raw_x = 0;
    int raw_y = 0;

    int filtered_x = 0;
    int filtered_y = 0;

    int last_event_x = -1;
    int last_event_y = -1;
    int axis_change_samples = 0;

    bool filter_initialized = false;

    bool button_state = false;
    bool button_candidate = false;
    bool button_event = false;

    int64_t button_change_time = 0;

    QueueHandle_t event_queue = nullptr;

    //Screen *screen = nullptr;

};
