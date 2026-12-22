
# name=ESP32 MIDI Controller

import channels
import midi

def OnInit():
    print("ESP32 MIDI Controller: init OK")

def OnPitchBend(event):
    # Pobierz aktualnie wybrany kanał instrumentu
    channel = channels.selectedChannel()

    # Odczytaj wartość Pitch Bend (0-16383)
    pitch = event.pitchBend

    # Przelicz na zakres od -1.0 do +1.0
    value = (pitch - 8192) / 8192.0

    # Ustaw Pitch Bend dla wybranego instrumentu
    channels.setChannelPitch(channel, value)

    # Zaznacz, że komunikat został obsłużony
    event.handled = True

def OnIdle():
    sync_selected_plugin()


# ============================================================
# ENCODERS CC16-CC19 + JOYSTICK X CC20 -> FLEX & SYNTH1
# ============================================================
import plugins

LAST_CC_VALUES = {
    16: 0,
    17: 0,
    18: 0,
    19: 0
}

def OnControlChange(event):

    cc = event.controlNum

    # CC20: joystick X -> Synth1 Filter Frequency
    # Dla innych wtyczek pozostawiamy domyslna obsluge MIDI w FL Studio.
    if cc == 20:
        try:
            channel = channels.selectedChannel()

            if not plugins.isValid(channel):
                return

            plugin_name = plugins.getPluginName(channel)
            joystick_param = PLUGIN_JOYSTICK_X_MAPS.get(plugin_name)

            if joystick_param is None:
                return

            value = float(event.controlVal) / 127.0

            plugins.setParamValue(
                value,
                joystick_param,
                channel
            )

            param_name = plugins.getParamName(
                joystick_param,
                channel
            )

            event.handled = True

            print(
                "{} | JOY X | {} = {:.3f}".format(
                    plugin_name,
                    param_name,
                    value
                )
            )

        except Exception as e:
            print("Joystick X error: {}".format(e))

        return

    # Obslugujemy tylko cztery enkodery CC16-CC19
    if cc not in (16, 17, 18, 19):
        return

    try:
        channel = channels.selectedChannel()

        if not plugins.isValid(channel):
            return

        plugin_name = plugins.getPluginName(channel)

        # Pobierz mapowanie dla aktualnej wtyczki
        encoder_map = PLUGIN_ENCODER_MAPS.get(plugin_name)

        # Nieobslugiwana wtyczka:
        # pozostawiamy domyslna obsluge CC w FL Studio
        if encoder_map is None:
            encoder_id = cc - 15
            value = int(event.controlVal)
            LAST_CC_VALUES[cc] = value
            send_cc_to_esp(
                encoder_id,
                cc,
                value
            )
            return

        encoder_id, param_index = encoder_map[cc]

        value = float(event.controlVal) / 127.0

        # Ustaw parametr aktualnej wtyczki
        plugins.setParamValue(
            value,
            param_index,
            channel
        )

        param_name = plugins.getParamName(
            param_index,
            channel
        )

        # Wyslij informacje do ESP32
        send_parameter_to_esp(
            encoder_id,
            param_index,
            param_name,
            value
        )

        event.handled = True

        print(
            "{} | ENC{} | {} = {:.3f}".format(
                plugin_name,
                encoder_id,
                param_name,
                value
            )
        )

    except Exception as e:
        print("Encoder error: {}".format(e))



# ============================================================
# ESP32 SYSEX - INFORMACJE O WTYCZCE I PARAMETRACH
# ============================================================

import device


# ============================================================
# MAPOWANIE ENKODEROW DLA POSZCZEGOLNYCH WTYCZEK
# ============================================================

PLUGIN_ENCODER_MAPS = {

    "Synth1 VSTi": {
        16: (1, 20),  # ENC1 - Filter Resonance
        17: (2, 16),  # ENC2 - Filter Decay
        18: (3, 21),  # ENC3 - Filter Amount
        19: (4, 23)   # ENC4 - Filter Saturation
    },

    "FLEX": {
        16: (1, 18),  # ENC1 - Filter cutoff
        17: (2, 19),  # ENC2 - Filter env amt
        18: (3, 20),  # ENC3 - Filter resonance
        19: (4, 30)   # ENC4 - Reverb mix
    }

}

# Osobne mapowanie joysticka X (CC20).
# Synth1: parametr #19 = *filter freq.
PLUGIN_JOYSTICK_X_MAPS = {
    "Synth1 VSTi": 19
}


def text_to_7bit(text):
    # SysEx: dane tekstowe musza miec zakres 0-127
    return [
        b & 0x7F
        for b in text.encode("ascii", "replace")[:40]
    ]


def send_sysex(message):
    try:
        if device.isAssigned():
            device.midiOutSysex(bytes(message))
            return True

    except Exception as e:
        print("SYSEX error: {}".format(e))

    return False


def send_plugin_name(plugin_name):
    name_bytes = text_to_7bit(plugin_name)

    message = [
        0xF0, 0x7D,
        0x45, 0x53, 0x50, 0x32,
        0x10,
        len(name_bytes)
    ]

    message.extend(name_bytes)
    message.append(0xF7)

    send_sysex(message)


def send_parameter_to_esp(encoder_id, param_index, param_name, value):
    midi_value = int(round(value * 127.0))
    name_bytes = text_to_7bit(param_name)

    message = [
        0xF0, 0x7D,
        0x45, 0x53, 0x50, 0x32,
        0x11,
        encoder_id,
        param_index,
        midi_value,
        len(name_bytes)
    ]

    message.extend(name_bytes)
    message.append(0xF7)

    send_sysex(message)

    print(
        "SYSEX ENC{}: {} = {}".format(
            encoder_id, param_name, midi_value
        )
    )
def send_cc_to_esp(encoder_id, cc_number, cc_value):

    message = [
        0xF0, 0x7D,
        0x45, 0x53, 0x50, 0x32,
        0x12,
        encoder_id,
        cc_number,
        int(cc_value)
    ]

    message.append(0xF7)

    send_sysex(message)

    print(
        "SYSEX ENC{}: CC{} = {}".format(
            encoder_id, cc_number, cc_value
        )
    )

# ============================================================
# WYSYLKA POCZATKOWEGO STANU WTYCZKI
# ============================================================

_last_sync_channel = None
_last_sync_plugin = None

# ============================================================
# OPOZNIENIE SYNCHRONIZACJI PLUGINU
# ============================================================

_idle_last_channel = None
_idle_last_plugin = None
_idle_sync_countdown = 0

SYNC_DELAY_TICKS = 15

def schedule_plugin_sync():
    global _sync_pending
    global _sync_wait

    _sync_pending = True
    _sync_wait = 0

def sync_selected_plugin():
    global _last_sync_channel
    global _last_sync_plugin

    try:
        channel = channels.selectedChannel()

        if not plugins.isValid(channel):
            return

        plugin_name = plugins.getPluginName(channel)

        if (channel == _last_sync_channel and
                plugin_name == _last_sync_plugin):
            return

        if not device.isAssigned():
            return

        print("")
        print("=== ESP32 INITIAL SYNC ===")
        print("Channel: {}".format(channel))
        print("Plugin: {}".format(plugin_name))

        # Wyslij nazwe aktualnej wtyczki
        send_plugin_name(plugin_name)

        # Pobierz mapowanie dla wybranej wtyczki
        encoder_map = PLUGIN_ENCODER_MAPS.get(plugin_name)

        if encoder_map is not None:

            for cc, (encoder_id, param_index) in encoder_map.items():

                param_name = plugins.getParamName(
                    param_index,
                    channel
                )

                param_value = get_initial_param_value(
                    plugin_name,
                    param_index,
                    channel
                )
                
                send_parameter_to_esp(
                    encoder_id,
                    param_index,
                    param_name,
                    param_value
                )

        else:
            
            print("No custom encoder mapping - default CC mode")

            for cc in (16, 17, 18, 19):

                encoder_id = cc - 15

                send_cc_to_esp(
                    encoder_id,
                    cc,
                    LAST_CC_VALUES[cc]
                )

        _last_sync_channel = channel
        _last_sync_plugin = plugin_name

        print("=== INITIAL SYNC COMPLETE ===")

    except Exception as e:
        print("Initial sync error: {}".format(e))


import transport
import general

# Numery nut MIDI przypisane do przycisków
BTN_REC = 60
BTN_PLAY = 61
BTN_STOP = 62
BTN_UNDO = 63
BTN_ENC1 = 64
BTN_ENC2 = 65
BTN_ENC3 = 66
BTN_ENC4 = 67

def OnMidiIn(event):

    # Interesują nas tylko komunikaty Note On / Note Off
    msg_type = event.status & 0xF0

    if msg_type not in (0x80, 0x90):
        return

    note = event.data1

    # Rozpoznanie naszych czterech przycisków
    if note not in (BTN_REC, BTN_PLAY, BTN_STOP, BTN_UNDO, BTN_ENC1, BTN_ENC2, BTN_ENC3, BTN_ENC4):
        return

    # Blokujemy komunikat MIDI, żeby nie uruchamiał nuty instrumentu
    event.handled = True

    # Reagujemy wyłącznie na naciśnięcie
    if msg_type == 0x80 or event.data2 == 0:
        return

    if note == BTN_REC:
        transport.globalTransport(
            midi.FPT_Record, 1, midi.PME_System
        )

    elif note == BTN_PLAY:
        transport.globalTransport(
            midi.FPT_Play, 1, midi.PME_System
        )

    elif note == BTN_STOP:
        transport.globalTransport(
            midi.FPT_Stop, 1, midi.PME_System
        )

    elif note == BTN_UNDO:
        general.undo()
    elif BTN_ENC1 <= note <= BTN_ENC4:

        encoder_id = note - 63

        link_encoder_to_last_tweaked(
            encoder_id,
            event
        )
def debug_synth1_parameters(channel):

    print("\n=== SYNTH1 PARAMETER SCAN ===")

    for i in range(14, 25):

        name = plugins.getParamName(i, channel)
        raw = plugins.getParamValue(i, channel)

        try:
            display = plugins.getParamValueString(i, channel)
        except:
            display = "N/A"

        print(
            "#{:02d} | {:25s} | raw={:.6f} | display={}".format(
                i, name, raw, display
            )
        )

    print("=== SCAN COMPLETE ===\n")
def debug_single_parameter(channel, index):

    print("\n=== PARAMETER TEST ===")

    for i in range(5):
        raw = plugins.getParamValue(index, channel)
        display = plugins.getParamValueString(index, channel)

        print(
            "RAW: {} | DISPLAY: {}".format(raw, display)
        )

    print("======================\n")
    

def get_initial_param_value(plugin_name, param_index, channel):

    if plugin_name == "Synth1 VSTi":

        display_value = plugins.getParamValueString(
            param_index,
            channel
        )

        value = float(display_value.strip())

        # Filter Amount: zakres -63 do +64
        if param_index == 21:
            normalized = (value + 63.0) / 127.0

        # Pozostale parametry Synth1: zakres 0-127
        else:
            normalized = value / 127.0

        # Zabezpieczenie zakresu
        normalized = max(0.0, min(1.0, normalized))

        return normalized

    return plugins.getParamValue(
        param_index,
        channel
    )

def link_encoder_to_last_tweaked(encoder_id, event):

    cc = 15 + encoder_id
    midi_channel = event.midiChan

    result = device.linkToLastTweaked(
        cc,
        midi_channel,
        False
    )

    print("Link ENC{} -> CC{} | Result: {}".format(
        encoder_id, cc, result
    ))


    print("==========================\n")
