
#include "sdk_config.h"
#include "nrfx_spim.h"
#include "nrfx_log.h"
#include "hal/nrf_gpio.h"
#include "app_error.h"
#include <string.h>

#include "n_frame_spi.h"

#define SPI_SCK NRF_GPIO_PIN_MAP(0, 6)
#define SPI_MOSI NRF_GPIO_PIN_MAP(0, 25)
#define SPI_MISO NRF_GPIO_PIN_MAP(0, 5)
#define SPI_CS NRF_GPIO_PIN_MAP(0, 7)
#define TEST_STRING "Hello World"
static uint8_t m_tx_buf[sizeof(TEST_STRING)] = TEST_STRING; /**< TX buffer. */
static uint8_t m_rx_buf[sizeof(TEST_STRING) + 1];           /**< RX buffer. */
static const uint8_t m_length = sizeof(m_tx_buf);
static volatile bool spim_xfer_done; /**< Flag used to indicate that SPIM instance completed the transfer. */
void spi_test_send(void);
static const nrfx_spim_t spi = NRFX_SPIM_INSTANCE(2);
void spim_event_handler(const nrfx_spim_evt_t *p_event, void *p_context)
{
    
    if (p_event->type == NRFX_SPIM_EVENT_DONE)
    {
        spim_xfer_done = true;
       
    }
}
void N_frame_spi_init(void)
{
   
    
    nrfx_spim_config_t spim_config = NRFX_SPIM_DEFAULT_CONFIG(SPI_SCK, SPI_MOSI, SPI_MISO, SPI_CS);
    
 
    spim_config.mode = NRF_SPIM_MODE_0;
    spim_config.bit_order = NRF_SPIM_BIT_ORDER_MSB_FIRST;
    spim_config.orc = 0xFF;
    
    spim_config.irq_priority = 6;
    
    nrfx_err_t err = nrfx_spim_init(&spi, &spim_config, spim_event_handler, NULL);
    
    
}

void N_frame_spi_send_frame(const uint8_t *pixels, size_t width, size_t height, uint8_t playpal_index)
{

    spi_test_send();
}

void spi_test_send(void)
{
    spim_xfer_done = false;

    nrfx_err_t err = nrfx_spim_xfer(&spi,
                                m_tx_buf, sizeof(m_tx_buf),
                                m_rx_buf, sizeof(m_rx_buf));
}
