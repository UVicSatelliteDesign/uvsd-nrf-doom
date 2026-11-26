
#include "n_frame_spi.h"
#include <nrfx_spis.h>
#include "board_config.h"
#include <stdint.h>

static const nrfx_spis_t m_spis = NRFX_SPIS_INSTANCE(1);

static uint8_t tx_buffer[3] = {0xAA, 0xBB, 0xCC};
static uint8_t rx_buffer[3] = {0};

static void spis_event_handler(
    nrfx_spis_evt_t const *p_event,
    void *p_context)
{
    (void)p_context;

    if (p_event->evt_type == NRFX_SPIS_XFER_DONE) {
        // Prepare buffers for the next SPI transaction.
        nrfx_spis_buffers_set(
            &m_spis,
            tx_buffer,
            sizeof(tx_buffer),
            rx_buffer,
            sizeof(rx_buffer)
        );
    }
}

void N_frame_spi_init(void)
{
    nrfx_spis_config_t spis_config =
        NRFX_SPIS_DEFAULT_CONFIG(
            DISPLAY_PIN_SCK,
            DISPLAY_PIN_MOSI,
            DISPLAY_PIN_MISO,
            DISPLAY_PIN_CS_N
        );

    spis_config.mode = NRF_SPIS_MODE_0;
    spis_config.bit_order = NRF_SPIS_BIT_ORDER_MSB_FIRST;

    nrfx_err_t err = nrfx_spis_init(
        &m_spis,
        &spis_config,
        spis_event_handler,
        NULL
    );

    if (err != NRFX_SUCCESS) {
        return;
    }

    // Arm the first transaction BEFORE the Pico asserts CS.
    err = nrfx_spis_buffers_set(
        &m_spis,
        tx_buffer,
        sizeof(tx_buffer),
        rx_buffer,
        sizeof(rx_buffer)
    );

    if (err != NRFX_SUCCESS) {
        // Handle initialization error.
        return;
    }
}


/* Basic frame sender: chunks raw pixel data into 64-byte SPI packets */
void N_frame_spi_send_frame(const uint8_t *pixels, size_t width, size_t height,
                            uint8_t playpal_index)
{
    uint8_t rx_buffer[3] = {0};
    uint8_t tx_buffer[3] = {0xAA, 0xBB, 0xCC};

    nrfx_spis_buffers_set(
        &m_spis,
        rx_buffer,
        sizeof(rx_buffer),
        tx_buffer,
        sizeof(tx_buffer));
}
