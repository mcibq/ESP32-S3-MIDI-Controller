#pragma once

#include <stddef.h>
#include <stdint.h>
#include "tinyusb.h"
#include "tinyusb_default_config.h"

#include "tinyusb_cdc_acm.h"
#include "tinyusb_console.h"

#include "tusb.h"
#include "class/midi/midi_device.h"
#include "my_encoder.h"
#include "screen_event.h"

// ==================================================
// USB MIDI DESCRIPTORS
// ==================================================

enum interface_count {
    ITF_NUM_MIDI = 0,
    ITF_NUM_MIDI_STREAMING,
    ITF_COUNT
};

enum usb_endpoints {
    EP_EMPTY = 0,
    EPNUM_MIDI,
};

#define TUSB_DESCRIPTOR_TOTAL_LEN \
    (TUD_CONFIG_DESC_LEN + CFG_TUD_MIDI * TUD_MIDI_DESC_LEN)

//class Screen;

class MidiController
{   
    public:


    void init();



    void sendCC(uint8_t controller, uint8_t value);
    void send_pitch_bend(uint16_t value);
    void processInput();
    bool getEvent(MidiEvent &event);

    void sendNote(uint8_t note, uint8_t velocity);
    
    
    private:
    void processMidiByte(uint8_t byte);
    void processSysEx();

    static constexpr size_t SYSEX_BUFFER_SIZE = 64;
    uint8_t sysex_buffer_[SYSEX_BUFFER_SIZE] = {};
    size_t sysex_length_ = 0;
    bool receiving_sysex_ = false;

    QueueHandle_t event_queue = nullptr;
};