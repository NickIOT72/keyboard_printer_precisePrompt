/*
 * ESP32-S3: 4x4 matrix keypad + SSD1306 — centered title, key shown after full
 * press/release using the largest CFB font (“bold”).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/display/cfb.h>
#include <zephyr/drivers/display.h>
#include <zephyr/dt-bindings/input/input-event-codes.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>

struct input_ev {
	uint16_t code;
	int32_t val;
};

K_MSGQ_DEFINE(input_ev_msgq, sizeof(struct input_ev), 32, 4);

static const struct device *disp;
static uint8_t font_title_idx;
static uint8_t font_key_idx;

static char keycode_to_char(uint16_t code)
{
	switch (code) {
	case INPUT_KEY_0:
		return '0';
	case INPUT_KEY_1:
		return '1';
	case INPUT_KEY_2:
		return '2';
	case INPUT_KEY_3:
		return '3';
	case INPUT_KEY_4:
		return '4';
	case INPUT_KEY_5:
		return '5';
	case INPUT_KEY_6:
		return '6';
	case INPUT_KEY_7:
		return '7';
	case INPUT_KEY_8:
		return '8';
	case INPUT_KEY_9:
		return '9';
	case INPUT_KEY_A:
		return 'A';
	case INPUT_KEY_B:
		return 'B';
	case INPUT_KEY_C:
		return 'C';
	case INPUT_KEY_D:
		return 'D';
	case INPUT_KEY_KPASTERISK:
		return '*';
	case INPUT_KEY_BACKSLASH:
		return '#';
	default:
		return '\0';
	}
}

static void input_cb(struct input_event *evt, void *user_data)
{
	struct input_ev ev;

	ARG_UNUSED(user_data);

	if (evt->type != INPUT_EV_KEY) {
		return;
	}

	ev.code = evt->code;
	ev.val = evt->value;
	(void)k_msgq_put(&input_ev_msgq, &ev, K_NO_WAIT);
}

INPUT_CALLBACK_DEFINE(NULL, input_cb, NULL);

static void pick_fonts(void)
{
	uint8_t fw, fh;
	int idx;
	int tallest = -1;
	uint8_t tallest_idx = 0;

	for (idx = 0; idx < 42; idx++) {
		if (cfb_get_font_size(disp, idx, &fw, &fh)) {
			break;
		}
		if ((int)fh > tallest) {
			tallest = fh;
			tallest_idx = idx;
		}
	}

	font_key_idx = tallest >= 0 ? tallest_idx : 0;

	for (idx = 0; idx < 42; idx++) {
		if (cfb_get_font_size(disp, idx, &fw, &fh)) {
			break;
		}
		if (fh <= 12 && fw > 0) {
			font_title_idx = idx;
			return;
		}
	}

	font_title_idx = 0;
}

static int setup_display(void)
{
	uint8_t fw, fh;
	int idx;

	if (!device_is_ready(disp)) {
		printf("Display not ready\n");
		return -ENODEV;
	}

	if (display_set_pixel_format(disp, PIXEL_FORMAT_MONO10) != 0) {
		if (display_set_pixel_format(disp, PIXEL_FORMAT_MONO01) != 0) {
			printf("Pixel format not supported\n");
			return -ENOTSUP;
		}
	}

	if (cfb_framebuffer_init(disp)) {
		printf("CFB init failed\n");
		return -EIO;
	}

	cfb_framebuffer_clear(disp, true);
	display_blanking_off(disp);

	for (idx = 0; idx < 42; idx++) {
		if (cfb_get_font_size(disp, idx, &fw, &fh)) {
			break;
		}
		cfb_framebuffer_set_font(disp, idx);
	}

	cfb_framebuffer_invert(disp);
	cfb_set_kerning(disp, 1);
	pick_fonts();
	return 0;
}

static void render_ui(char key)
{
	const char *title = "Key pressed";
	const int w = cfb_get_display_parameter(disp, CFB_DISPLAY_WIDTH);
	const int h = cfb_get_display_parameter(disp, CFB_DISPLAY_HEIGHT);
	uint8_t tw, th;
	uint8_t kw, kh;
	char key_str[2];
	int title_x;
	int key_x;
	int key_y;

	cfb_framebuffer_clear(disp, false);

	cfb_framebuffer_set_font(disp, font_title_idx);
	cfb_get_font_size(disp, font_title_idx, &tw, &th);
	title_x = (w - (int)strlen(title) * (int)tw) / 2;
	if (title_x < 0) {
		title_x = 0;
	}
	cfb_draw_text(disp, title, title_x, 2);

	if (key != '\0') {
		cfb_framebuffer_set_font(disp, font_key_idx);
		cfb_get_font_size(disp, font_key_idx, &kw, &kh);
		key_str[0] = key;
		key_str[1] = '\0';
		key_x = (w - (int)kw) / 2;
		key_y = (h - (int)kh) / 2;
		cfb_draw_text(disp, key_str, key_x, key_y);
	}

	cfb_framebuffer_finalize(disp);
}

static bool wait_key_press(char *out_char, uint16_t *out_code)
{
	struct input_ev ev;

	for (;;) {
		(void)k_msgq_get(&input_ev_msgq, &ev, K_FOREVER);
		if (ev.val == 0) {
			continue;
		}

		*out_char = keycode_to_char(ev.code);
		if (*out_char == '\0') {
			continue;
		}

		*out_code = ev.code;
		return true;
	}
}

static void wait_key_release(uint16_t code)
{
	struct input_ev ev;

	for (;;) {
		(void)k_msgq_get(&input_ev_msgq, &ev, K_FOREVER);
		if (ev.val == 0 && ev.code == code) {
			return;
		}
	}
}

int main(void)
{
	char ch;
	uint16_t code;

	disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	if (setup_display() != 0) {
		return -1;
	}

	render_ui('\0');

	for (;;) {
		(void)wait_key_press(&ch, &code);
		wait_key_release(code);
		render_ui(ch);
	}

	return 0;
}
