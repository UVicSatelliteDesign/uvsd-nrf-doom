#include "n_frame_spi.h"   // declares N_frame_spi_init / N_frame_spi_send_frame

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>

#include "nrf.h"
#include "nrf_gpio.h"
#include "board_config.h"

#define FRAME_SYNC0 0xAA
#define FRAME_SYNC1 0x55
#define FRAME_TYPE_DOOM_FRAME 0x02

#define FRAME_XFER_LEN   512        // must equal XFER_LEN on the Pico
#define FRAME_WAIT_SPINS 4000000u   // bounded wait so a stalled transfer cannot hang the game

static uint8_t txbuf[FRAME_XFER_LEN];   // DMA source, must stay in RAM and stable while busy
static uint8_t rxbuf[FRAME_XFER_LEN];
static uint8_t stage[FRAME_XFER_LEN];
static size_t  stage_len;
static bool    frame_failed;

static bool spim_wait_end(void)
{
    for (uint32_t n = 0; n < FRAME_WAIT_SPINS; n++)
    {
        if (NRF_FRAME_SPIM->EVENTS_END)
        {
            NRF_FRAME_SPIM->EVENTS_END = 0;
            return true;
        }
    }
    return false;
}

static bool spim_xfer(const uint8_t *tx, size_t len)
{
    NRF_FRAME_SPIM->TXD.PTR    = (uint32_t)tx;
    NRF_FRAME_SPIM->TXD.MAXCNT = len;
    NRF_FRAME_SPIM->RXD.PTR    = (uint32_t)rxbuf;
    NRF_FRAME_SPIM->RXD.MAXCNT = len;

    nrf_gpio_pin_clear(PIN_CS_N);

    NRF_FRAME_SPIM->EVENTS_END = 0;
    NRF_FRAME_SPIM->TASKS_START = 1;

    bool ok = spim_wait_end();

    nrf_gpio_pin_set(PIN_CS_N);

    if (!ok)
    {
        NRF_FRAME_SPIM->TASKS_STOP = 1;
        NRF_FRAME_SPIM->EVENTS_END = 0;
    }

    return ok;
}

// Hand the staged block to the SPI master.
static bool flush_block(void)
{
    if (stage_len == 0)
        return true;

    memcpy(txbuf, stage, stage_len);
    memset(txbuf + stage_len, 0, FRAME_XFER_LEN - stage_len);  // pad final block with idle bytes
    stage_len = 0;

    return spim_xfer(txbuf, FRAME_XFER_LEN);
}

void N_frame_spi_init(void)
{
    nrf_gpio_cfg_output(PIN_CS_N);
    nrf_gpio_pin_set(PIN_CS_N);

    NRF_FRAME_SPIM->ENABLE = SPIM_ENABLE_ENABLE_Disabled;

    NRF_FRAME_SPIM->PSEL.SCK  = PIN_SCK;
    NRF_FRAME_SPIM->PSEL.MOSI = PIN_MOSI;
    NRF_FRAME_SPIM->PSEL.MISO = PIN_MISO;
    NRF_FRAME_SPIM->PSEL.CSN  = 0xFFFFFFFFUL;  // disconnected, CSN handled manually

    NRF_FRAME_SPIM->FREQUENCY = SPIM_FREQUENCY_FREQUENCY_M4;
    NRF_FRAME_SPIM->CONFIG = 0;     // mode 0, MSB first (Pico spi_init default)
    NRF_FRAME_SPIM->ORC = 0x00;

    NRF_FRAME_SPIM->TXD.LIST = 0;
    NRF_FRAME_SPIM->RXD.LIST = 0;

    NRF_FRAME_SPIM->EVENTS_END = 0;
    NRF_FRAME_SPIM->ENABLE = SPIM_ENABLE_ENABLE_Enabled;
}

// ---- encoding (unchanged from the UART version) ----

static uint16_t crc16_update(uint16_t crc, uint8_t data)
{
    crc ^= (uint16_t)data << 8;
    for (int i = 0; i < 8; i++)
        crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    return crc;
}

static size_t rle_run_length(const uint8_t *pixels, size_t i, size_t len)
{
    uint8_t value = pixels[i];
    size_t run = 1;
    while (i + run < len && pixels[i + run] == value && run < 255)
        run++;
    return run;
}

static size_t rle_encoded_size(const uint8_t *pixels, size_t len)
{
    size_t encoded = 0, i = 0;
    while (i < len)
    {
        i += rle_run_length(pixels, i, len);
        encoded += 2;
    }
    return encoded;
}

// The only transport-specific piece: append to the staging block, flush when full.
static void stream_putc(uint8_t b)
{
    if (frame_failed)
        return;
    stage[stage_len++] = b;
    if (stage_len == FRAME_XFER_LEN && !flush_block())
        frame_failed = true;   // transfer failed or stalled: drop the rest, receiver will see a CRC error and resync
}

static void send_byte(uint8_t b, uint16_t *crc)
{
    stream_putc(b);
    *crc = crc16_update(*crc, b);
}

void N_frame_spi_send_frame(const uint8_t *pixels, size_t width, size_t height, uint8_t playpal_index)
{
    frame_failed = false;
    stage_len = 0;

    size_t npixels = width * height;
    uint32_t payload_len = (uint32_t)(1 + rle_encoded_size(pixels, npixels));
    uint16_t crc = 0xFFFF;

    stream_putc(FRAME_SYNC0);
    stream_putc(FRAME_SYNC1);

    send_byte(FRAME_TYPE_DOOM_FRAME, &crc);
    send_byte(payload_len & 0xFF, &crc);
    send_byte((payload_len >> 8) & 0xFF, &crc);
    send_byte((payload_len >> 16) & 0xFF, &crc);
    send_byte((payload_len >> 24) & 0xFF, &crc);
    send_byte(playpal_index, &crc);

    size_t i = 0;
    while (i < npixels)
    {
        size_t run = rle_run_length(pixels, i, npixels);
        send_byte((uint8_t)run, &crc);
        send_byte(pixels[i], &crc);
        i += run;
    }

    stream_putc(crc & 0xFF);
    stream_putc((crc >> 8) & 0xFF);

    if (!frame_failed)
        flush_block();   // pushes the last partial block (zero padded)
}
