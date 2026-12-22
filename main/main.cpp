#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_err.h"
#include "esp_log.h"

#include "my_encoder.h"
#include "screen.h"
#include "joystick.h"
#include "midi.h"
#include "button.h"

// =====================================================
// GLOBAL VARIABLES
// =====================================================

static const char *TAG = "ESP_MIDI_CONTROLLER";

uint16_t last_pitch = 8192;

static MyEncoder encoders;
static Screen screen;
static Joystick joystick;
static Button buttons;
static MidiController midi_controller;

// =====================================================
// MAIN
// =====================================================


extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Starting MIDI Controller");
    
    midi_controller.init();
    screen.init();
    ESP_ERROR_CHECK(joystick.init());
    ESP_ERROR_CHECK(encoders.init());
    ESP_ERROR_CHECK(buttons.init());

    JoystickEvent joystickEvent;
    EncoderEvent encoderEvent;
    MidiEvent midiEvent;
    ButtonEvent buttonEvent;
    bool screenEventSent = false;
    
    while (true)
    {
        midi_controller.processInput();
        joystick.update();
        buttons.update();
        screenEventSent = false;

        if (midi_controller.getEvent(midiEvent))
        {
            if (midiEvent.type == MidiEventType::PluginParameter) {
                encoders.receiveFirstValue(
                    midiEvent.parameter_value,
                    midiEvent.encoder_id - 1
                );
            }
            screen.sendMidiEvent(midiEvent);
            screenEventSent = true;
        }
        if (encoders.getEvent(encoderEvent, 0))
        {
            ESP_LOGI(TAG, "Encoder %d event type=%d value=%ld",
                encoderEvent.encoder_id + 1,
                static_cast<int>(encoderEvent.type),
                static_cast<long>(encoderEvent.value));

            if (!screenEventSent &&
                encoderEvent.type != EncoderEventType::ROTATED) {
                screen.sendEncoderEvent(encoderEvent);
                screenEventSent = true;
            }
            
            if (encoderEvent.type == EncoderEventType::ROTATED)
            {
                midi_controller.sendCC(
                    MyEncoder::encoder_cc[encoderEvent.encoder_id],
                    encoderEvent.value
                );
            }
            if (encoderEvent.type == EncoderEventType::BUTTON_PRESSED)
            {
                midi_controller.sendNote(MyEncoder::button_notes[encoderEvent.encoder_id], 100);
            }
            else if (encoderEvent.type == EncoderEventType::BUTTON_RELEASED)
            {
                midi_controller.sendNote(MyEncoder::button_notes[encoderEvent.encoder_id], 0);
            }
        }

        
        if (joystick.getEvent(joystickEvent))
        {
            
            ESP_LOGI(TAG, "Joystick event type=%d X=%d Y=%d",
                     static_cast<int>(joystickEvent.type),
                     joystickEvent.x,
                     joystickEvent.y);
            
            if (joystickEvent.type == JoystickEventType::XAXIS_CHANGED)
            {
                midi_controller.sendCC(
                    20,
                    static_cast<uint8_t>(joystickEvent.xCC)
                );
            }
            else if (joystickEvent.type == JoystickEventType::YAXIS_CHANGED)
            {
                const int pitch = joystickEvent.pitchBend;
                const int pitch_delta = abs(pitch - static_cast<int>(last_pitch));

                if (pitch != last_pitch &&
                    (pitch_delta >= 4 || pitch == 8192))
                {
                    midi_controller.send_pitch_bend(
                        static_cast<uint16_t>(pitch));
                    last_pitch = static_cast<uint16_t>(pitch);
                }
            }
            if (!screenEventSent)
            {
                screen.sendJoystickEvent(joystickEvent);
                screenEventSent = true;
            }
        }
        
        if( buttons.getEvent(buttonEvent))
        {
            ESP_LOGI(TAG, "Button event type=%d button_id=%d",
                     static_cast<int>(buttonEvent.type),
                     buttonEvent.button_id);
            if (!screenEventSent)
            {
                screen.sendButtonEvent(buttonEvent);
                screenEventSent = true;
            }
            if (buttonEvent.type == ButtonEventType::BUTTON_PRESSED)
            {
                midi_controller.sendNote(Button::button_notes[buttonEvent.button_id], 100);
            }
            else if (buttonEvent.type == ButtonEventType::BUTTON_RELEASED)
            {
                midi_controller.sendNote(Button::button_notes[buttonEvent.button_id], 0);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    
}
