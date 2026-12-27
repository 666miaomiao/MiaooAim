#pragma once
#include "esp_err.h"
#include <stdint.h>
typedef void *spi_device_handle_t;
typedef struct {
    uint32_t flags, length;
    union { const void *tx_buffer; uint8_t tx_data[4]; };
    uint32_t rxlength;
    union { void *rx_buffer; uint8_t rx_data[4]; };
    int override_freq_hz;
} spi_transaction_t;
typedef struct {
    int sclk_io_num, mosi_io_num, miso_io_num, quadwp_io_num, quadhd_io_num, max_transfer_sz;
} spi_bus_config_t;
typedef struct {
    int clock_speed_hz, mode, spics_io_num, queue_size;
    uint32_t flags;
    unsigned cs_ena_pretrans, cs_ena_posttrans;
} spi_device_interface_config_t;
#define SPI_DEVICE_HALFDUPLEX (1U << 4)
#define SPI_DEVICE_3WIRE (1U << 2)
#define SPI_TRANS_USE_TXDATA (1U << 3)
#define SPI_TRANS_USE_RXDATA (1U << 2)
#define SPI2_HOST 2
#define SPI_DMA_CH_AUTO 0
esp_err_t spi_device_transmit(spi_device_handle_t handle, spi_transaction_t *tx);
esp_err_t spi_bus_initialize(int host, const spi_bus_config_t *config, int dma);
esp_err_t spi_bus_add_device(int host, const spi_device_interface_config_t *config, spi_device_handle_t *handle);
esp_err_t spi_bus_remove_device(spi_device_handle_t handle);
