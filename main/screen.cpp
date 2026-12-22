
#include "screen.h"

#include <string.h>
#include <stdio.h>

#include "esp_err.h"
#include "esp_log.h"
#include "font7.h"

static const char *TAG = "Screen";

#define OLED_SDA       GPIO_NUM_8
#define OLED_SCL       GPIO_NUM_9
#define OLED_ADDR      0x3C

#define OLED_WIDTH     128
#define OLED_HEIGHT    32

#define SCREEN_TIMEOUT_MS 5000
#define SCREEN_CONTROL_HOLD_MS 200

Screen::Screen()
{
    _width = OLED_WIDTH;
    _height = OLED_HEIGHT;
    _sda = OLED_SDA;
    _scl = OLED_SCL;
    _addr = OLED_ADDR;
}


// =====================================================
// INITIALIZATION
// =====================================================

void Screen::init()
{
    if (_oled_device != nullptr) {
        ESP_LOGW(TAG, "Screen already initialized");
        return;
    }

    // I2C BUS
    i2c_master_bus_config_t bus_config = {};

    bus_config.i2c_port = I2C_NUM_0;
    bus_config.sda_io_num = _sda;
    bus_config.scl_io_num = _scl;
    bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
    bus_config.glitch_ignore_cnt = 7;
    bus_config.flags.enable_internal_pullup = true;

    ESP_ERROR_CHECK(
        i2c_new_master_bus(&bus_config, &_i2c_bus)
    );

    // OLED DEVICE
    i2c_device_config_t device_config = {};

    device_config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    device_config.device_address = _addr;
    device_config.scl_speed_hz = 400000;
    device_config.scl_wait_us = 20000;

    ESP_ERROR_CHECK(
        i2c_master_bus_add_device(
            _i2c_bus,
            &device_config,
            &_oled_device
        )
    );

    // SSD1306 INITIALIZATION
    const uint8_t init_sequence[] = {
        0xAE,
        0xD5, 0x80,
        0xA8, 0x1F,
        0xD3, 0x00,
        0x40,
        0x8D, 0x14,
        0x20, 0x00,
        0xA1,
        0xC8,
        0xDA, 0x02,
        0x81, 0x8F,
        0xD9, 0xF1,
        0xDB, 0x40,
        0xA4,
        0xA6,
        0xAF
    };

    for (size_t i = 0; i < sizeof(init_sequence); i++)
    {
        uint8_t data[] = {
            0x00,
            init_sequence[i]
        };

        ESP_ERROR_CHECK(
            i2c_master_transmit(
                _oled_device,
                data,
                sizeof(data),
                1000
            )
        );
    }

    clear();
    refresh();

    // EVENT QUEUE
    event_queue = xQueueCreate(32, sizeof(ScreenEvent));

    if (!event_queue) {
        ESP_LOGE(TAG, "Queue creation failed");
        return;
    }

    // SCREEN TASK
    BaseType_t result = xTaskCreate(
        [](void *arg) {
            static_cast<Screen *>(arg)->task();
        },
        "screen_task",
        4096,
        this,
        3,
        nullptr
    );

    if (result != pdPASS) {
        ESP_LOGE(TAG, "Screen task creation failed");
        vQueueDelete(event_queue);
        event_queue = nullptr;
        return;
    }

    ESP_LOGI(TAG, "OLED initialized");

}


// =====================================================
// CLEAR FRAMEBUFFER
// =====================================================

void Screen::clear()
{
    memset(_framebuffer, 0, sizeof(_framebuffer));
}


// =====================================================
// REFRESH OLED
// =====================================================

void Screen::refresh()
{
    if (_oled_device == nullptr) {
        return;
    }

    // Set column and page addressing window
    const uint8_t address_commands[][2] = {
        {0x00, 0x21},
        {0x00, 0x00},
        {0x00, 0x7F},
        {0x00, 0x22},
        {0x00, 0x00},
        {0x00, 0x03}
    };

    for (const auto &command : address_commands)
    {
        ESP_ERROR_CHECK(
            i2c_master_transmit(
                _oled_device,
                command,
                sizeof(command),
                1000
            )
        );
    }

    uint8_t data[1 + sizeof(_framebuffer)];

    data[0] = 0x40;

    memcpy(
        &data[1],
        _framebuffer,
        sizeof(_framebuffer)
    );

    ESP_ERROR_CHECK(
        i2c_master_transmit(
            _oled_device,
            data,
            sizeof(data),
            1000
        )
    );
}


// =====================================================
// RENDER
// =====================================================

void Screen::render(
    const char *line1,
    const char *line2,
    int scale1,
    int scale2
)
{
    clear();

    text_centered(1, line1, scale1);
    text_centered(17, line2, scale2);

    refresh();
}


// =====================================================
// DRAW CHARACTER WITH SCALING
// =====================================================

void Screen::char_scaled(int x, int y, char c, int scale)
{
    int index = font_get_index(c);

    for (int row = 0; row < 7; row++)
    {
        for (int col = 0; col < 5; col++)
        {
            if (font5x7[index][row] & (1 << (4 - col)))
            {
                for (int dy = 0; dy < scale; dy++)
                {
                    for (int dx = 0; dx < scale; dx++)
                    {
                        pixel(
                            x + col * scale + dx,
                            y + row * scale + dy
                        );
                    }
                }
            }
        }
    }
}


// =====================================================
// DRAW TEXT
// =====================================================

void Screen::text_scaled(
    int x,
    int y,
    const char *text,
    int scale
)
{
    while (*text)
    {
        char_scaled(x, y, *text, scale);

        x += 6 * scale;
        text++;

        if (x >= _width) {
            break;
        }
    }
}


// =====================================================
// CENTERED TEXT
// =====================================================

void Screen::text_centered(
    int y,
    const char *text,
    int scale
)
{
    int width = strlen(text) * 6 * scale;

    int x = (_width - width) / 2;

    if (x < 0) {
        x = 0;
    }

    text_scaled(x, y, text, scale);
}


// =====================================================
// DRAW PIXEL
// =====================================================

void Screen::pixel(int x, int y)
{
    if (x < 0 || x >= _width ||
        y < 0 || y >= _height) {
        return;
    }

    _framebuffer[x + (y / 8) * _width] |=
        (1 << (y % 8));
}


// =====================================================
// SEND EVENT
// =====================================================

void Screen::sendEncoderEvent(const EncoderEvent &event)
{
    if (event_queue == nullptr) {
        ESP_LOGE(TAG, "Cannot display encoder event: screen queue is unavailable");
        return;
    }

    ScreenEvent screen_event{};
    screen_event.type = ScreenEventType::Encoder;
    screen_event.encoder = event;
    if (xQueueSend(event_queue, &screen_event, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Screen event queue full; encoder event dropped");
    }
}

void Screen::sendJoystickEvent(const JoystickEvent &event)
{
    if (event_queue == nullptr) {
        ESP_LOGE(TAG, "Cannot display joystick event: screen queue is unavailable");
        return;
    }

    ScreenEvent screen_event{};
    screen_event.type = ScreenEventType::Joystick;
    screen_event.joystick = event;
    BaseType_t result;
    if (event.type == JoystickEventType::XAXIS_CHANGED || event.type == JoystickEventType::YAXIS_CHANGED) {
        result = xQueueSend(event_queue, &screen_event, 0);
    } else {
        result = xQueueSendToFront(
            event_queue,
            &screen_event,
            pdMS_TO_TICKS(10)
        );
    }

    if (result != pdTRUE) {
        ESP_LOGW(TAG, "Screen event queue full; joystick event dropped");
    }
}
void Screen::sendMidiEvent(const MidiEvent &event)
{
    if (event_queue == nullptr) {
        ESP_LOGE(TAG, "Cannot display MIDI event: screen queue is unavailable");
        return;
    }

    ScreenEvent screen_event{};
    screen_event.type = ScreenEventType::Midi;
    screen_event.midi = event;
    if (xQueueSend(event_queue, &screen_event, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Screen event queue full; MIDI event dropped");
    }
}
void Screen::sendButtonEvent(const ButtonEvent &event)
{
    if (event_queue == nullptr) {
        ESP_LOGE(TAG, "Cannot display button event: screen queue is unavailable");
        return;
    }

    ScreenEvent screen_event{};
    screen_event.type = ScreenEventType::Button;
    screen_event.button = event;
    if (xQueueSend(event_queue, &screen_event, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Screen event queue full; button event dropped");
    }
}

// =====================================================
// SCREEN TASK
// =====================================================

void Screen::task()
{
    ScreenEvent event;
    //MyEncoder::Event enc_event;
    //Joystick::JoystickEvent joy_event;
    TickType_t last_event_time = 0;
    bool event_active = false;
    // flaga, ktora wskazuje czy bylo zdarzenie midi, aby nie nadpisywac go innymi zdarzeniami
    //bool midi_active = false;

    // Initial screen
    render("MIDI", "Controller", 2, 2);

    while (true)
    {
        if (xQueueReceive(
                event_queue,
                &event,
                pdMS_TO_TICKS(20)) == pdTRUE)
        {
            TickType_t now = xTaskGetTickCount();
            switch (event.type)
            {
                case ScreenEventType::Encoder:
                    //if (!midi_active)
                    //{
                        showEncoderEvent(event.encoder);
                    //}
                    break;

                case ScreenEventType::Joystick:
                    showJoystickEvent(event.joystick);
                    break;

                case ScreenEventType::Midi:
                    showMidiEvent(event.midi);
                    //midi_active = true;
                    break;

                case ScreenEventType::Button:
                    showButtonEvent(event.button);
                    break;

                /*case ScreenEventType::PluginParameter:
                    showPluginParameter(
                        event.name,
                        event.parameter_index,
                        event.parameter_value
                    );
                    break;*/
            }

            last_event_time = now;
            event_active = true;
            }
        

        // Return to idle screen after 5 seconds
        if (event_active &&
            (xTaskGetTickCount() - last_event_time) >=
            pdMS_TO_TICKS(SCREEN_TIMEOUT_MS))
        {
            render("MIDI", "Controller", 2, 2);
            event_active = false;
        }
    }
}


// =====================================================
// SHOW ENCODER EVENT
// =====================================================

void Screen::showEncoderEvent(const EncoderEvent &event)
{
    char line1[22];
    char line2[22];

    if (event.encoder_id < 0 || event.encoder_id >= 4) {
        ESP_LOGW(TAG, "Ignoring event with invalid encoder id %d", event.encoder_id);
        return;
    }

    switch (event.type)
    {
        case EncoderEventType::ROTATED:
            //enc_val [event.encoder_id] += event.value;
            snprintf(
                line1,
                sizeof(line1),
                //"ENCODER %d",
                //event.encoder_id + 1
                "CC %d",
                MyEncoder::encoder_cc[event.encoder_id]
            );

            snprintf(
                line2,
                sizeof(line2),
                "%d",
                event.value
            );

            break;


        case EncoderEventType::BUTTON_PRESSED:

            snprintf(
                line1,
                sizeof(line1),
                "ENCODER %d",
                event.encoder_id + 1
            );

            snprintf(
                line2,
                sizeof(line2),
                "PRESSED"
            );

            break;


        case EncoderEventType::BUTTON_RELEASED:

            snprintf(
                line1,
                sizeof(line1),
                "CC %d",
                MyEncoder::encoder_cc[event.encoder_id]
            );

            snprintf(
                line2,
                sizeof(line2),
                "ASSIGNED"
            );

            break;

        default:
            ESP_LOGW(TAG, "Ignoring unsupported encoder event type");
            return;
    }

    render(line1, line2, 2, 2);
}
// =====================================================
// SHOW JOYSTICK EVENT
// =====================================================

void Screen::showJoystickEvent(const JoystickEvent &event)
{
    char line1[22];
    char line2[22];

    switch (event.type)
    {
        case JoystickEventType::XAXIS_CHANGED:            
            snprintf(
                line1,
                sizeof(line1),
                "FILTER");
            snprintf(
                line2,
                sizeof(line2),
                "%d",
                event.xCC);
            break;
        case JoystickEventType::YAXIS_CHANGED:
            /*snprintf(
                line1,
                sizeof(line1),
                "JOY X=%d",
                event.x);

            snprintf(
                line2,
                sizeof(line2),
                "JOY Y=%d",
                event.y);*/
            snprintf(
                line1,
                sizeof(line1),
                "PITCH BEND");
            snprintf(
                line2,
                sizeof(line2),
                "%d",
                event.pitchBend);
            break;

        case JoystickEventType::BUTTON_PRESSED:

            snprintf(
                line1,
                sizeof(line1),
                "JOYSTICK"
            );

            snprintf(
                line2,
                sizeof(line2),
                "PRESSED"
            );

            break;
        case JoystickEventType::BUTTON_RELEASED:

            snprintf(
                line1,
                sizeof(line1),
                "JOYSTICK"
            );

            snprintf(
                line2,
                sizeof(line2),
                "RELEASED"
            );

            break;

        default:
            ESP_LOGW(TAG, "Ignoring unsupported joystick event type");
            return;
    }
    render(line1, line2, 2, 2);
}

void Screen::showMidiEvent(const MidiEvent &event)
{
    char line1[22];
    char line2[22];
    
    switch (event.type)
    {
        case MidiEventType::PluginName:
            snprintf(
                line1,
                sizeof(line1),
                "PLUGIN"
            );

            snprintf(
                line2,
                sizeof(line2),
                "%.*s",
                (int)sizeof(line2) - 1,
                event.name
            );
            render(line1, line2, 2, 2);
            vTaskDelay(pdMS_TO_TICKS(500));
            break;

        case MidiEventType::PluginParameter:

            snprintf(
                line1,
                sizeof(line1),
                "%.*s",
                (int)sizeof(line1) - 1,
                event.name
            );

            snprintf(
                line2,
                sizeof(line2),
                "%d",
                event.parameter_value
            );
            render(line1, line2, 1, 2);
            //vTaskDelay(pdMS_TO_TICKS(200));
            break;
        case MidiEventType::CC:
            snprintf(
                line1,
                sizeof(line1),
                "CC %u",
                static_cast<unsigned>(event.cc_index)
            );

            snprintf(
                line2,
                sizeof(line2),
                "%u",
                static_cast<unsigned>(event.cc_value)
            );
            render(line1, line2, 1, 2);
            //vTaskDelay(pdMS_TO_TICKS(200));
            break;
        default:
            ESP_LOGW(TAG, "Ignoring unsupported MIDI event type");
            return;
    }

    
}
void Screen::showButtonEvent(const ButtonEvent &event)
{
    char line1[22];
    char line2[22];

    switch (event.type)
    {
    case ButtonEventType::BUTTON_PRESSED:

        switch (event.button_id)
        {
        case 0:            
            snprintf(
                line1,
                sizeof(line1),
                "RECORD"
            );

            snprintf(
                line2,
                sizeof(line2),
                "ACTIVE");
            break;
        case 1:            
            snprintf(
                line1,
                sizeof(line1),
                "PLAY"
            );

            snprintf(
                line2,
                sizeof(line2),
                "PAUSE");
            break;

        case 2:            
            snprintf(
                line1,
                sizeof(line1),
                "STOP"
            );

            snprintf(
                line2,
                sizeof(line2),
                "PRESSED");
            break;
        case 3:            
            snprintf(
                line1,
                sizeof(line1),
                "UNDO"
            );

            snprintf(
                line2,
                sizeof(line2),
                "PRESSED");
            break;
        default:
            break;
        }

        //vTaskDelay(pdMS_TO_TICKS(1200));
        render(line1, line2, 2, 2);
        break;

    case ButtonEventType::BUTTON_RELEASED:

        /*snprintf(
            line1,
            sizeof(line1),
            "BUTTON %d",
            event.button_id + 1
        );

        snprintf(
            line2,
            sizeof(line2),
            "RELEASED"
        );*/
        
        break;

    default:
        ESP_LOGW(TAG, "Ignoring unsupported button event type");
        return;
    }

    
}
