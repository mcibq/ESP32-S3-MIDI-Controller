
#pragma once

#include <stdint.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"

#include "my_encoder.h"
#include "joystick.h"
#include "screen_event.h"

class Screen
{
public:
    Screen();

    void init();
    
    void refresh();
    void clear();
    void render(const char *line1, const char *line2, int scale1, int scale2);
    void sendEncoderEvent(const EncoderEvent &event);
    void sendJoystickEvent(const JoystickEvent &event);
    void sendMidiEvent(const MidiEvent &event);
    void sendButtonEvent(const ButtonEvent &event);
    void sendPluginName(const char *name);
    void sendPluginParameter(
        const char *name,
        uint8_t parameter_index,
        uint8_t parameter_value
    );

private:
    int _width = 128;
    int _height = 32;

    gpio_num_t _sda;
    gpio_num_t _scl;
    int _addr;

    // Uchwyty I2C dostępne dla wszystkich metod klasy
    i2c_master_bus_handle_t _i2c_bus = nullptr;
    i2c_master_dev_handle_t _oled_device = nullptr;
    
    // Bufor OLED 128x32
    uint8_t _framebuffer[128 * 32 / 8] = {};

    void text_scaled(int x,
    int y,
    const char *text,
    int scale);
    void text_centered(int y,
    const char *text,
    int scale);
    void char_scaled(int x, int y, char c, int scale);
    void pixel(int x, int y);

    QueueHandle_t event_queue = nullptr;

    void task();

    void showEncoderEvent(const EncoderEvent &event);
    void showJoystickEvent(const JoystickEvent &event);
    void showMidiEvent(const MidiEvent &event);
    void showButtonEvent(const ButtonEvent &event);
    void showPluginName(const char *name);
    void showPluginParameter(
        const char *name,
        uint8_t parameter_index,
        uint8_t parameter_value
    );
    int enc_val[4] = {64, 64, 64, 64};
    
};
