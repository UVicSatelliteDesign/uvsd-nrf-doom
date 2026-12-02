
#include "sdk_config.h"
#include "nrfx_spim.h"
#include "nrfx_log.h"
#include "hal/nrf_gpio.h"
#include "app_error.h"
#include <string.h>
#include "ring_buffer.h"
#include "n_frame_spi.h"
#include "nrf_delay.h"

#define SPI_SCK NRF_GPIO_PIN_MAP(0, 6)
#define SPI_MOSI NRF_GPIO_PIN_MAP(0, 25)
#define SPI_MISO NRF_GPIO_PIN_MAP(0, 5)
#define SPI_CS NRF_GPIO_PIN_MAP(0, 7)
#define TEST_STRING "Hello World"

#define FRAME_SYNC0 0xAA
#define FRAME_SYNC1 0x55
#define FRAME_TYPE_DOOM_FRAME 0x02

static ring_buffer_t frame_spi_tx_buf; /**< TX buffer. */
static ring_buffer_t frame_spi_rx_buf; /**< RX buffer. */
static const uint8_t m_length = 1;
static volatile bool spim_xfer_done; /**< Flag used to indicate that SPIM instance completed the transfer. */
void spi_test_send(void);
static const nrfx_spim_t spi = NRFX_SPIM_INSTANCE(2);

#define SPI_CHUNK 32
static uint8_t m_chunk[SPI_CHUNK];

static void spi_flush_tx(void)
{
    for (;;)
    {
        size_t n = 0;
        while (n < SPI_CHUNK && ring_buffer_pop(&frame_spi_tx_buf, &m_chunk[n]))
        {

            n++;
        }
        if (n == 0)
        {
            break;
        }

        spim_xfer_done = false;
        nrfx_spim_xfer_desc_t desc = NRFX_SPIM_XFER_TX(m_chunk, n);
        APP_ERROR_CHECK(nrfx_spim_xfer(&spi, &desc, 0));
        while (!spim_xfer_done)
        {
            __WFE();
        }
        NRFX_DELAY_US(50); // give slave time to re-arm
    }
}

static size_t rle_run_length(const uint8_t *pixels, size_t i, size_t len)
{
    uint8_t value = pixels[i];
    size_t run = 1;
    while (i + run < len && pixels[i + run] == value && run < 255)
    {
        run++;
    }
    return run;
}

bool spi_has_data(void) { return !ring_buffer_is_empty(&frame_spi_rx_buf); }

static uint16_t crc16_update(uint16_t crc, uint8_t data)
{
    crc ^= (uint16_t)data << 8;
    for (int i = 0; i < 8; i++)
    {
        if (crc & 0x8000)
        {
            crc = (crc << 1) ^ 0x1021;
        }
        else
        {
            crc <<= 1;
        }
    }
    return crc;
}

static void N_frame_spi_putc(uint8_t ch)
{
    while (!ring_buffer_add(&frame_spi_tx_buf, ch))
    {
        spi_flush_tx();
    }
}

static void send_byte_no_crc(uint8_t b)
{
    while (!ring_buffer_add(&frame_spi_tx_buf, b))
    {
        spi_flush_tx();
    }
}

static void send_byte(uint8_t b, uint16_t *crc)
{
    send_byte_no_crc(b);
    *crc = crc16_update(*crc, b);
}

// Counts the encoded size without emitting anything, so LENGTH can be sent
// before PAYLOAD without buffering the whole RLE-encoded frame in RAM.
static size_t rle_encoded_size(const uint8_t *pixels, size_t len)
{
    size_t encoded = 0;
    size_t i = 0;
    while (i < len)
    {
        i += rle_run_length(pixels, i, len);
        encoded += 2;
    }
    return encoded;
}

void spim_event_handler(const nrfx_spim_evt_t *p_event, void *p_context)
{

    if (p_event->type == NRFX_SPIM_EVENT_DONE)
    {
        spim_xfer_done = true;
    }
}

void N_frame_spi_init(void)
{
    // Configure CS as manual GPIO output
    nrf_gpio_cfg_output(SPI_CS);
    nrf_gpio_pin_set(SPI_CS); // Idle HIGH

    nrfx_spim_config_t spim_config = NRFX_SPIM_DEFAULT_CONFIG(
        SPI_SCK,
        SPI_MOSI,
        SPI_MISO,
        NRFX_SPIM_PIN_NOT_USED // Do NOT let driver pulse CS on every 32-byte chunk
    );

    spim_config.frequency = NRF_SPIM_FREQ_1M;
    spim_config.mode = NRF_SPIM_MODE_1;
    spim_config.bit_order = NRF_SPIM_BIT_ORDER_MSB_FIRST;
    spim_config.orc = 0xFF;

    init_ring_buffer(&frame_spi_tx_buf);
    init_ring_buffer(&frame_spi_rx_buf);

    APP_ERROR_CHECK(nrfx_spim_init(&spi, &spim_config, spim_event_handler, NULL));
}
void N_frame_spi_send_frame(const uint8_t *pixels, size_t w, size_t h, uint8_t pal)
{
    size_t npixels = w * h;
    uint32_t payload_len = (uint32_t)(1 + rle_encoded_size(pixels, npixels));
    uint16_t crc = 0xFFFF;

    // 1. Assert CS LOW for the ENTIRE frame
    nrf_gpio_pin_clear(SPI_CS);
    

    // 2. Queue header
    send_byte_no_crc(FRAME_SYNC0); // Don't CRC the sync bytes
    send_byte_no_crc(FRAME_SYNC1);
    send_byte(FRAME_TYPE_DOOM_FRAME, &crc);
    send_byte(payload_len & 0xFF, &crc);
    send_byte((payload_len >> 8) & 0xFF, &crc);
    send_byte((payload_len >> 16) & 0xFF, &crc);
    send_byte((payload_len >> 24) & 0xFF, &crc);
    send_byte(pal, &crc);

    // 3. Queue RLE pixels (automatically flushing chunks when full)
    size_t i = 0;
    while (i < npixels)
    {
        size_t run = rle_run_length(pixels, i, npixels);
        send_byte((uint8_t)run, &crc);
        send_byte(pixels[i], &crc);
        i += run;
    }

    // 4. Queue CRC
    send_byte_no_crc(crc & 0xFF);
    send_byte_no_crc((crc >> 8) & 0xFF);

    // 5. Flush any remaining bytes
    spi_flush_tx();

    // 6. Deassert CS HIGH now that the entire frame is done
   
    nrf_gpio_pin_set(SPI_CS);
}