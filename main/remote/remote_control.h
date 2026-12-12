#pragma once

#include "esp_err.h"

/**
 * Remote control through the USB speaker's own buttons.
 *
 * The speaker (e.g. a JBL Charge) reports its buttons over USB HID; the USB
 * host driver decodes them (audio_output_set_key_callback) and this module
 * turns them into player actions:
 *
 *   volume up / down   -> output volume +/- RADIO_REMOTE_VOLUME_STEP %
 *                         (repeats while the button is held)
 *   play/pause         -> stop / resume the stream (single click)
 *   play/pause x2      -> next station (double click within
 *                         RADIO_REMOTE_DOUBLE_CLICK_MS)
 *   next-track key     -> next station
 *   mute key           -> mute / restore the volume
 */

/**
 * Start the remote-control task and register for the speaker's key events.
 */
esp_err_t remote_control_start(void);
