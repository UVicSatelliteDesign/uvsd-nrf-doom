#ifndef N_FRAME_SPI_H
#define N_FRAME_SPI_H

#include <stdint.h>
#include <stddef.h>

// One-way SPI master used to stream rendered frames off the board.
// Independent of the display SPIM and the SD card SPI instances.

void N_frame_spi_init(void);

// Sends one DOOM_FRAME packet: PLAYPAL index byte + RLE-encoded pixels.
// pixels must be width*height bytes of 8-bit palette indices.
void N_frame_spi_send_frame(const uint8_t *pixels, size_t width, size_t height, uint8_t playpal_index);

#define PIN_SCK  NRF_GPIO_PIN_MAP(0, 6)
#define PIN_MISO NRF_GPIO_PIN_MAP(0, 5)
#define PIN_MOSI NRF_GPIO_PIN_MAP(0, 25)
#define PIN_CS_N NRF_GPIO_PIN_MAP(0, 7)

#endif
