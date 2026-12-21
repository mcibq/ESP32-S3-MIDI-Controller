#include "midi.h"

#include <string.h>

#include "esp_log.h"
#include "screen.h"

#define MIDI_CHANNEL 0

static const char *TAG = "MIDI_CONTROLLER";



const char *usb_strings[] = {
    (char[]){0x09, 0x04},
    "DIY Controller",
    "ESP32-S3 MIDI Controller",
    "000001",
    "ESP32-S3 MIDI Controller"
};

const uint8_t midi_config_descriptor[] = {
    TUD_CONFIG_DESCRIPTOR(
        1,
        ITF_COUNT,
        0,
        TUSB_DESCRIPTOR_TOTAL_LEN,
        0,
        100
    ),

    TUD_MIDI_DESCRIPTOR(
        ITF_NUM_MIDI,
        4,
        EPNUM_MIDI,
        (0x80 | EPNUM_MIDI),
        64
    )
};

// ==================================================
// MIDI
// ==================================================

//static uint8_t cc_value = INITIAL_VALUE;
void MidiController::init()
{
    event_queue = xQueueCreate(32, sizeof(MidiEvent));
    // USB MIDI
    tinyusb_config_t tusb_cfg = TINYUSB_DEFAULT_CONFIG();

    tusb_cfg.descriptor.string = usb_strings;
    tusb_cfg.descriptor.string_count =
        sizeof(usb_strings) / sizeof(usb_strings[0]);

    tusb_cfg.descriptor.full_speed_config =
        midi_config_descriptor;

    ESP_ERROR_CHECK(tinyusb_driver_install(&tusb_cfg));

}

void MidiController::sendCC(uint8_t controller, uint8_t value)
{
    if (!tud_midi_mounted()) {
        return;
    }

    uint8_t message[3] = {
        0xB0 | MIDI_CHANNEL,
        controller,
        value
    };

    tud_midi_stream_write(0, message, sizeof(message));
}


void MidiController::sendNote(uint8_t note, uint8_t velocity)
{
    if (!tud_midi_mounted()) {
        return;
    }

    uint8_t message[3] = {
        static_cast<uint8_t>((velocity > 0 ? 0x90 : 0x80) | MIDI_CHANNEL),
        note,
        velocity
    };

    tud_midi_stream_write(0, message, sizeof(message));
}


void MidiController::send_pitch_bend(uint16_t value)
{
    //ESP_LOGI("MIDI", "Proba wyslania Pitch Bend: %u", value);

    if (!tud_midi_mounted())
    {
        //ESP_LOGW("MIDI", "USB MIDI nie jest zamontowane!");
        return;
    }

    if (value > 16383)
        value = 16383;

    uint8_t message[3] = {
        0xE0,
        static_cast<uint8_t>(value & 0x7F),
        static_cast<uint8_t>((value >> 7) & 0x7F)
    };

    tud_midi_stream_write(
        0,
        message,
        sizeof(message)
    );

    //ESP_LOGI("MIDI", "Pitch Bend: %u | Wyslano bajtow: %lu",
    //         value, (unsigned long)sent);
}

void MidiController::processInput()
{
    if (!tud_midi_mounted()) {
        return;
    }

    uint8_t input[32];
    while (tud_midi_available() > 0) {
        const uint32_t bytes_read =
            tud_midi_stream_read(input, sizeof(input));
        if (bytes_read == 0) {
            break;
        }

        for (uint32_t i = 0; i < bytes_read; ++i) {
            processMidiByte(input[i]);
        }
    }
}

void MidiController::processMidiByte(uint8_t byte)
{
    if (byte == 0xF0) {
        sysex_length_ = 0;
        receiving_sysex_ = true;
    }

    if (!receiving_sysex_) {
        return;
    }

    if (byte >= 0xF8) {
        return;
    }

    if (sysex_length_ >= sizeof(sysex_buffer_)) {
        ESP_LOGW(TAG, "Discarding oversized MIDI SysEx message");
        sysex_length_ = 0;
        receiving_sysex_ = false;
        return;
    }

    sysex_buffer_[sysex_length_++] = byte;

    if (byte == 0xF7) {
        processSysEx();
        sysex_length_ = 0;
        receiving_sysex_ = false;
    } else if ((byte & 0x80) != 0 && byte != 0xF0) {
        ESP_LOGW(TAG, "Discarding malformed MIDI SysEx message");
        sysex_length_ = 0;
        receiving_sysex_ = false;
    }
}

void MidiController::processSysEx()
{
    MidiEvent event{};

    static constexpr uint8_t SYSEX_PREFIX[] = {
        0xF0, 0x7D, 'E', 'S', 'P', '2'
    };
    static constexpr size_t MAX_TEXT_LENGTH = 40;
    const size_t prefix_length = sizeof(SYSEX_PREFIX);

    if (sysex_length_ < prefix_length + 3 ||
        memcmp(sysex_buffer_, SYSEX_PREFIX, prefix_length) != 0) {
        ESP_LOGW(TAG, "Ignoring unknown or truncated SysEx message");
        return;
    }

    char text[MAX_TEXT_LENGTH + 1] = {};
    const uint8_t command = sysex_buffer_[prefix_length];

    if (command == 0x10) {
        const size_t text_length = sysex_buffer_[prefix_length + 1];
        const size_t expected_length = prefix_length + 3 + text_length;
        if (text_length > MAX_TEXT_LENGTH ||
            sysex_length_ != expected_length) {
            ESP_LOGW(TAG, "Invalid plugin-name SysEx length");
            return;
        }

        const size_t text_offset = prefix_length + 2;
        for (size_t i = 0; i < text_length; ++i) {
            const uint8_t character = sysex_buffer_[text_offset + i];
            text[i] = character >= 0x20 && character <= 0x7E
                ? static_cast<char>(character)
                : ' ';
        }

        ESP_LOGI(TAG, "FL Studio plugin: %s", text);
        //screen.sendPluginName(text);
        event.type = MidiEventType::PluginName;
        snprintf(event.name, sizeof(event.name), "%s", text);
        if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
                ESP_LOGW(TAG, "Midi event queue full");
            }
        return;
    }

    if (command == 0x11) {
        if (sysex_length_ < prefix_length + 6) {
            ESP_LOGW(TAG, "Truncated parameter SysEx message");
            return;
        }

        const size_t parameter_offset = prefix_length + 1;
        const uint8_t encoder_id = sysex_buffer_[parameter_offset];
        const uint8_t parameter_index = sysex_buffer_[parameter_offset + 1];
        const uint8_t parameter_value = sysex_buffer_[parameter_offset + 2];
        const size_t text_length = sysex_buffer_[parameter_offset + 3];
        const size_t expected_length = prefix_length + 6 + text_length;
        if (text_length > MAX_TEXT_LENGTH ||
            sysex_length_ != expected_length ||
            encoder_id < 1 ||
            encoder_id > 4 ||
            parameter_index > 0x7F ||
            parameter_value > 0x7F) {
            ESP_LOGW(TAG, "Invalid parameter SysEx message");
            return;
        }

        const size_t text_offset = parameter_offset + 4;
        for (size_t i = 0; i < text_length; ++i) {
            const uint8_t character = sysex_buffer_[text_offset + i];
            text[i] = character >= 0x20 && character <= 0x7E
                ? static_cast<char>(character)
                : ' ';
        }

        ESP_LOGI(
            TAG,
            "FL Studio encoder %u, parameter %u (%s): %u/127",
            encoder_id,
            parameter_index,
            text,
            parameter_value
        );
        event.type = MidiEventType::PluginParameter;
        snprintf(event.name, sizeof(event.name), "%s", text);
        event.encoder_id = encoder_id;
        event.parameter_index = parameter_index;
        event.parameter_value = parameter_value;
        if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
                ESP_LOGW(TAG, "Midi event queue full");
            }
        /*screen.sendMidiEvent({
            MidiEventType::PluginParameter,
            {},
            text,
            parameter_index,
            parameter_value
        });*/
        //screen.sendPluginParameter(text, parameter_index, parameter_value);
        return;
    }

    if (command == 0x12) {
        const size_t expected_length = prefix_length + 5;
        const size_t data_offset = prefix_length + 1;
        if (sysex_length_ != expected_length) {
            ESP_LOGW(TAG, "Invalid CC SysEx length");
            return;
        }

        const uint8_t encoder_id = sysex_buffer_[data_offset];
        const uint8_t cc_index = sysex_buffer_[data_offset + 1];
        const uint8_t cc_value = sysex_buffer_[data_offset + 2];
        if (encoder_id < 1 ||
            encoder_id > 4 ||
            cc_index > 0x7F ||
            cc_value > 0x7F) {
            ESP_LOGW(TAG, "Invalid CC SysEx data");
            return;
        }

        ESP_LOGI(
            TAG,
            "Encoder %u: CC %u = %u",
            encoder_id,
            cc_index,
            cc_value
        );
        event.type = MidiEventType::CC;
        event.encoder_id = encoder_id;
        event.cc_index = cc_index;
        event.cc_value = cc_value;
        if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
            ESP_LOGW(TAG, "Midi event queue full");
        }
        return;
    }

    ESP_LOGW(TAG, "Ignoring unsupported SysEx command 0x%02X", command);
}
bool MidiController::getEvent(MidiEvent &event)
{
    return event_queue != nullptr &&
        xQueueReceive(event_queue, &event, 0) == pdTRUE;
}