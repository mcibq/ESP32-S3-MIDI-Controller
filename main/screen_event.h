#pragma once
#include <stdint.h>

enum class ScreenEventType
{
    Encoder,
    Joystick,
    Midi,
    Button
    //PluginName,
    //PluginParameter
};
enum class MidiEventType
{
    PluginName,
    PluginParameter,
    CC
};
struct MidiEvent
{
    MidiEventType type;

    char name[41];
    uint8_t encoder_id;
    uint8_t parameter_index;
    uint8_t parameter_value;
    uint8_t cc_index;
    uint8_t cc_value;
};
enum class JoystickEventType
    {        
        XAXIS_CHANGED,
        YAXIS_CHANGED,
        BUTTON_PRESSED,
        BUTTON_RELEASED
    };
    struct JoystickEvent
    {
        JoystickEventType type;

        int x = 0;
        int y = 0;
        int pitchBend = 8192;
        int xCC = 0;
    };
enum class EncoderEventType {
        ROTATED,
        BUTTON_PRESSED,
        BUTTON_RELEASED
    };

    struct EncoderEvent {
        int encoder_id;
        EncoderEventType type;
        uint8_t value;
    };

enum class ButtonEventType
    {
        BUTTON_PRESSED,
        BUTTON_RELEASED
    };
    struct ButtonEvent
    {
        ButtonEventType type;
        int button_id;
    };


struct ScreenEvent
{
    ScreenEventType type;
    EncoderEvent encoder;
    JoystickEvent joystick;
    ButtonEvent button;
    MidiEvent midi;
};
