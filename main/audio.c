#include "audio.h"

#include "board_config.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "audio";

static i2s_chan_handle_t s_tx;
static i2s_chan_handle_t s_rx;
static bool s_input_on;
static bool s_output_on;
// Capture et lecture activent les canaux : sans verrou, un double appel arrêtait la carte.
static SemaphoreHandle_t s_rx_lock;
static SemaphoreHandle_t s_tx_lock;
static volatile int s_volume = AUDIO_VOLUME_DEFAULT;
static volatile int s_floor;

static i2s_std_config_t slot_config(uint32_t rate, i2s_std_slot_mask_t mask, gpio_num_t bclk, gpio_num_t ws, gpio_num_t dout, gpio_num_t din)
{
    i2s_std_config_t cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = bclk,
            .ws = ws,
            .dout = dout,
            .din = din,
        },
    };
    cfg.slot_cfg.slot_mask = mask;
    return cfg;
}

esp_err_t audio_init(void)
{
    i2s_chan_config_t tx_chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    tx_chan.auto_clear = true;
    ESP_ERROR_CHECK(i2s_new_channel(&tx_chan, &s_tx, NULL));
    i2s_std_config_t tx_cfg = slot_config(BOARD_AUDIO_SAMPLE_RATE, I2S_STD_SLOT_LEFT, BOARD_SPK_BCLK, BOARD_SPK_LRCK, BOARD_SPK_DOUT, I2S_GPIO_UNUSED);
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_tx, &tx_cfg));

    i2s_chan_config_t rx_chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    ESP_ERROR_CHECK(i2s_new_channel(&rx_chan, NULL, &s_rx));
    i2s_std_config_t rx_cfg = slot_config(BOARD_AUDIO_SAMPLE_RATE, I2S_STD_SLOT_RIGHT, BOARD_MIC_SCK, BOARD_MIC_WS, I2S_GPIO_UNUSED, BOARD_MIC_DIN);
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx, &rx_cfg));

    s_rx_lock = xSemaphoreCreateMutex();
    s_tx_lock = xSemaphoreCreateMutex();
    if (s_rx_lock == NULL || s_tx_lock == NULL) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "audio prêt");
    return ESP_OK;
}

void audio_set_volume(int volume)
{
    s_volume = volume < 0 ? 0 : (volume > 100 ? 100 : volume);
}

void audio_set_floor(int volume)
{
    s_floor = volume;
}

int audio_get_volume(void)
{
    return s_volume;
}

void audio_set_input(bool enable)
{
    xSemaphoreTake(s_rx_lock, portMAX_DELAY);
    if (enable != s_input_on) {
        ESP_ERROR_CHECK(enable ? i2s_channel_enable(s_rx) : i2s_channel_disable(s_rx));
        s_input_on = enable;
    }
    xSemaphoreGive(s_rx_lock);
}

void audio_set_output(bool enable)
{
    xSemaphoreTake(s_tx_lock, portMAX_DELAY);
    if (enable != s_output_on) {
        ESP_ERROR_CHECK(enable ? i2s_channel_enable(s_tx) : i2s_channel_disable(s_tx));
        s_output_on = enable;
    }
    xSemaphoreGive(s_tx_lock);
}

int audio_read(int16_t *samples, int count)
{
    int32_t raw[256];
    if (count > 256) {
        count = 256;
    }
    size_t bytes = 0;
    xSemaphoreTake(s_rx_lock, portMAX_DELAY);
    const esp_err_t err = i2s_channel_read(s_rx, raw, (size_t)count * sizeof(int32_t), &bytes, 200);
    xSemaphoreGive(s_rx_lock);
    if (err != ESP_OK) {
        return 0;
    }
    const int got = (int)(bytes / sizeof(int32_t));
    for (int i = 0; i < got; i++) {
        // Le micro sort 24 bits utiles dans un mot de 32 bits.
        int32_t value = raw[i] >> 12;
        if (value > INT16_MAX) {
            value = INT16_MAX;
        } else if (value < -INT16_MAX) {
            value = -INT16_MAX;
        }
        samples[i] = (int16_t)value;
    }
    return got;
}

int audio_write(const int16_t *samples, int count)
{
    int32_t raw[256];
    int written = 0;
    // Courbe quadratique, plus régulière à l'oreille. Le maximum reste à la moitié de la
    // pleine échelle : le petit haut-parleur sature vite.
    const int32_t volume = s_volume > s_floor ? s_volume : s_floor;
    const int32_t gain = volume * volume * 32768 / 10000;
    while (written < count) {
        int chunk = count - written;
        if (chunk > 256) {
            chunk = 256;
        }
        for (int i = 0; i < chunk; i++) {
            raw[i] = (int32_t)samples[written + i] * gain;
        }
        size_t bytes = 0;
        xSemaphoreTake(s_tx_lock, portMAX_DELAY);
        const esp_err_t err = i2s_channel_write(s_tx, raw, (size_t)chunk * sizeof(int32_t), &bytes, 200);
        xSemaphoreGive(s_tx_lock);
        if (err != ESP_OK) {
            break;
        }
        written += (int)(bytes / sizeof(int32_t));
    }
    return written;
}
