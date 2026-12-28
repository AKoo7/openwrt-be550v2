// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * be550v2-ledd: LED display daemon for the TP-Link Archer BE550 v2 front
 * LED controller MCU (I2C address 0x50).
 *
 * Reimplements the stock /usr/bin/led_combination state machine:
 *  - /etc/config/led_combination defines events (priority, mutex, dur,
 *    keep, cmd, rgb_cmd).
 *  - Events arrive as ubus events on object "leds":
 *      ubus send leds '{"event":"INTERNET_UP"}'
 *  - The highest-priority (lowest numeric priority) active event controls
 *    the display.  A 100 ms tick expires events with a duration and
 *    reconciles the display with the top active event.
 *  - cmd is the single-byte TP-Link LED protocol command; rgb_cmd sends
 *    the 12-byte RGB effect frame built from /etc/config/led_settings
 *    section "settings" (mode, color1, color2, speed).
 *
 * The RGB frame CRC is the stock variant: CRC16-XMODEM (poly 0x1021,
 * init 0) over the 10 payload bytes followed by two zero bytes, stored
 * big-endian in bytes 10-11.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>
#include <libubox/blobmsg.h>
#include <libubox/uloop.h>
#include <libubus.h>
#include <uci.h>

#define LED_I2C_ADDR		0x50
#define LED_EVENT_MAX		64
#define LED_MUTEX_MAX		16
#define LED_NAME_LEN		64
#define LED_ACTIVE_MAX		32
#define LED_FRAME_LEN		12
#define LED_TICK_MS		100
#define LED_POLL_TICKS		10	/* every second */

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(x)		(sizeof(x) / sizeof((x)[0]))
#endif

struct led_option {
	char name[LED_NAME_LEN];
	int priority;
	long long dur;		/* milliseconds, -1 = no expiry */
	int keep;
	int cmd;
	int refresh_rgb;
	int rgb_cmd;
	int num_mutex;
	char mutex[LED_MUTEX_MAX][LED_NAME_LEN];
};

struct active_event {
	int opt;
	long long remaining;	/* milliseconds, -1 = never */
};

static struct led_option options[LED_EVENT_MAX];
static int num_options;
static struct active_event active[LED_ACTIVE_MAX];
static int num_active;

static int i2c_fd = -1;
static struct ubus_context *ubus_ctx;
static struct ubus_event_handler leds_handler;
static struct uloop_timeout tick_timer;
static int tick_count;

static char display_name[LED_NAME_LEN];
static bool power_known;
static bool power_on;
static bool wifi_up_state;

static void led_apply_power_state(bool force);

static const struct {
	const char *name;
	uint8_t code;
} rgb_modes[] = {
	{ "none",     0xc0 },
	{ "breathing", 0xc1 },
	{ "flash",    0xc2 },
	{ "rainbow",  0xc3 },
	{ "spectrum", 0xc4 },
	{ "comet",    0xc5 },
	{ "wave",     0xc6 },
	{ "fire",     0xc7 },
	{ "ripple",   0xc8 },
	{ "mountain", 0xc9 },
	{ "night",    0xca },
	{ "loop",     0xcb },
	{ "static",   0xcc },
};

static uint16_t crc16_byte(uint16_t crc, uint8_t byte)
{
	uint32_t c = (uint32_t)byte | 0x100;
	uint32_t r = crc;
	int i;

	for (i = 0; i < 8; i++) {
		r <<= 1;
		c <<= 1;
		if (c & 0x100)
			r += 1;
		if (r & 0x10000)
			r ^= 0x1021;
	}

	return r & 0xffff;
}

static uint16_t crc16_zero_padded(const uint8_t *buf, size_t len)
{
	uint16_t crc = 0;
	size_t i;

	for (i = 0; i < len; i++)
		crc = crc16_byte(crc, buf[i]);

	/* Stock led_combination appends two zero bytes to the CRC input. */
	crc = crc16_byte(crc, 0);
	crc = crc16_byte(crc, 0);

	return crc;
}

static int i2c_write_raw(const uint8_t *buf, size_t len)
{
	struct i2c_msg msg = {
		.addr = LED_I2C_ADDR,
		.flags = 0,
		.len = (uint16_t)len,
		.buf = (uint8_t *)buf,
	};
	struct i2c_rdwr_ioctl_data data = {
		.msgs = &msg,
		.nmsgs = 1,
	};

	if (i2c_fd < 0)
		return -ENODEV;
	if (ioctl(i2c_fd, I2C_RDWR, &data) < 0)
		return -errno;
	return 0;
}

static int i2c_read_raw(uint8_t *buf, size_t len)
{
	struct i2c_msg msg = {
		.addr = LED_I2C_ADDR,
		.flags = I2C_M_RD,
		.len = (uint16_t)len,
		.buf = buf,
	};
	struct i2c_rdwr_ioctl_data data = {
		.msgs = &msg,
		.nmsgs = 1,
	};

	if (i2c_fd < 0)
		return -ENODEV;
	if (ioctl(i2c_fd, I2C_RDWR, &data) < 0)
		return -errno;
	return 0;
}

static int led_open_i2c(void)
{
	int bus, fallback = -1;
	char path[PATH_MAX];

	for (bus = 0; bus < 32; bus++) {
		char sysfs[PATH_MAX], resolved[PATH_MAX];
		struct stat st;

		snprintf(path, sizeof(path), "/dev/i2c-%d", bus);
		if (fallback < 0 && stat(path, &st) == 0)
			fallback = bus;

		snprintf(sysfs, sizeof(sysfs),
			 "/sys/bus/i2c/devices/i2c-%d/of_node", bus);
		if (!realpath(sysfs, resolved))
			continue;
		if (strstr(resolved, "78b7000")) {
			i2c_fd = open(path, O_RDWR);
			if (i2c_fd >= 0) {
				syslog(LOG_INFO, "using LED I2C bus %d", bus);
				return 0;
			}
		}
	}

	if (fallback >= 0) {
		snprintf(path, sizeof(path), "/dev/i2c-%d", fallback);
		i2c_fd = open(path, O_RDWR);
		if (i2c_fd >= 0) {
			syslog(LOG_INFO, "using fallback LED I2C bus %d",
			       fallback);
			return 0;
		}
	}

	syslog(LOG_ERR, "failed to open LED controller I2C bus");
	return -1;
}

static int send_mcu_cmd(uint8_t cmd, int retries)
{
	int i, ret;

	for (i = 0; i < retries; i++) {
		ret = i2c_write_raw(&cmd, 1);
		if (!ret)
			return 0;
		usleep((i + 1) * 10000);
	}

	syslog(LOG_ERR, "send MCU command 0x%02x failed: %d", cmd, ret);
	return ret;
}

static int send_rgb_frame(const uint8_t *frame, size_t len)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = i2c_write_raw(frame, len);
		if (!ret)
			return 0;
		usleep((i + 1) * 10000);
	}

	syslog(LOG_ERR, "send RGB frame failed: %d", ret);
	return ret;
}

static int find_option(const char *name)
{
	int i;

	for (i = 0; i < num_options; i++)
		if (!strcmp(options[i].name, name))
			return i;

	return -1;
}

static int parse_uci_int(struct uci_context *ctx, struct uci_section *s,
			 const char *opt, int def)
{
	const char *v = uci_lookup_option_string(ctx, s, opt);

	return v ? atoi(v) : def;
}

static int load_event_config(void)
{
	struct uci_context *ctx;
	struct uci_package *pkg = NULL;
	struct uci_element *e;

	ctx = uci_alloc_context();
	if (!ctx)
		return -1;

	if (uci_load(ctx, "led_combination", &pkg) != UCI_OK) {
		syslog(LOG_ERR, "failed to load /etc/config/led_combination");
		uci_free_context(ctx);
		return -1;
	}

	num_options = 0;
	uci_foreach_element(&pkg->sections, e) {
		struct uci_section *s = uci_to_section(e);
		struct led_option *o;
		struct uci_option *mutex;
		const char *v;

		if (num_options >= LED_EVENT_MAX)
			break;

		o = &options[num_options];
		memset(o, 0, sizeof(*o));
		snprintf(o->name, sizeof(o->name), "%s", s->e.name);
		o->priority = parse_uci_int(ctx, s, "priority", 60);

		v = uci_lookup_option_string(ctx, s, "dur");
		o->dur = v ? atoll(v) : -1;
		o->keep = parse_uci_int(ctx, s, "keep", 1);
		o->cmd = parse_uci_int(ctx, s, "cmd", 0);
		o->refresh_rgb = parse_uci_int(ctx, s, "refresh_rgb", 0);
		o->rgb_cmd = parse_uci_int(ctx, s, "rgb_cmd", 0);

		mutex = uci_lookup_option(ctx, s, "mutex");
		if (mutex && mutex->type == UCI_TYPE_LIST) {
			struct uci_element *me;

			uci_foreach_element(&mutex->v.list, me) {
				if (o->num_mutex >= LED_MUTEX_MAX)
					break;
				snprintf(o->mutex[o->num_mutex],
					 sizeof(o->mutex[0]), "%s", me->name);
				o->num_mutex++;
			}
		}

		num_options++;
	}

	uci_unload(ctx, pkg);
	uci_free_context(ctx);
	syslog(LOG_INFO, "loaded %d LED events", num_options);
	return 0;
}

static bool active_has(const char *name)
{
	int i;

	for (i = 0; i < num_active; i++)
		if (!strcmp(options[active[i].opt].name, name))
			return true;

	return false;
}

static void remove_active_index(int idx)
{
	if (idx < 0 || idx >= num_active)
		return;

	if (idx < num_active - 1)
		memmove(&active[idx], &active[idx + 1],
			(num_active - idx - 1) * sizeof(active[0]));
	num_active--;
}

static void remove_active_name(const char *name)
{
	int i = 0;

	while (i < num_active) {
		if (!strcmp(options[active[i].opt].name, name))
			remove_active_index(i);
		else
			i++;
	}
}

static int add_active(int opt_idx, long long dur)
{
	struct led_option *o = &options[opt_idx];
	int pos;

	if (num_active >= LED_ACTIVE_MAX)
		return -1;

	/* Same-name event replaces/resets the previous one. */
	remove_active_name(o->name);

	/* Ascending numeric priority; newest first on equal priority. */
	pos = 0;
	while (pos < num_active &&
	       options[active[pos].opt].priority < o->priority)
		pos++;

	if (pos < num_active)
		memmove(&active[pos + 1], &active[pos],
			(num_active - pos) * sizeof(active[0]));
	active[pos].opt = opt_idx;
	active[pos].remaining = dur;
	num_active++;
	return 0;
}

static int parse_rgb_color(const char *str, uint8_t out[3])
{
	const char *s = str;
	unsigned int r, g, b;

	if (!s)
		return -1;
	if (s[0] == '#')
		s++;
	if (strlen(s) != 6)
		return -1;
	if (sscanf(s, "%2x%2x%2x", &r, &g, &b) != 3)
		return -1;
	if (r > 0xff || g > 0xff || b > 0xff)
		return -1;
	out[0] = r;
	out[1] = g;
	out[2] = b;
	return 0;
}

static int send_rgb_effect(void)
{
	struct uci_context *ctx;
	struct uci_package *pkg = NULL;
	struct uci_section *s;
	const char *mode, *color1, *color2, *speed;
	uint8_t c1[3], c2[3], frame[LED_FRAME_LEN];
	uint16_t crc;
	int code = -1;
	size_t i;

	ctx = uci_alloc_context();
	if (!ctx)
		return -1;

	if (uci_load(ctx, "led_settings", &pkg) != UCI_OK) {
		syslog(LOG_ERR, "failed to load led_settings for RGB effect");
		uci_free_context(ctx);
		return -1;
	}

	s = uci_lookup_section(ctx, pkg, "settings");
	if (!s) {
		syslog(LOG_ERR, "led_settings.settings section missing");
		uci_unload(ctx, pkg);
		uci_free_context(ctx);
		return -1;
	}

	mode = uci_lookup_option_string(ctx, s, "mode");
	color1 = uci_lookup_option_string(ctx, s, "color1");
	color2 = uci_lookup_option_string(ctx, s, "color2");
	speed = uci_lookup_option_string(ctx, s, "speed");

	if (!mode || !color1 || !color2 || !speed) {
		syslog(LOG_ERR, "led_settings.settings is incomplete");
		uci_unload(ctx, pkg);
		uci_free_context(ctx);
		return -1;
	}

	for (i = 0; i < ARRAY_SIZE(rgb_modes); i++) {
		if (!strcmp(mode, rgb_modes[i].name)) {
			code = rgb_modes[i].code;
			break;
		}
	}
	if (code < 0) {
		syslog(LOG_ERR, "invalid RGB mode '%s'", mode);
		uci_unload(ctx, pkg);
		uci_free_context(ctx);
		return -1;
	}

	if (parse_rgb_color(color1, c1) || parse_rgb_color(color2, c2)) {
		syslog(LOG_ERR, "invalid RGB colours '%s' '%s'",
		       color1, color2);
		uci_unload(ctx, pkg);
		uci_free_context(ctx);
		return -1;
	}

	memset(frame, 0, sizeof(frame));
	frame[0] = code;
	frame[1] = c1[0];
	frame[2] = c1[1];
	frame[3] = c1[2];
	frame[4] = c2[0];
	frame[5] = c2[1];
	frame[6] = c2[2];
	/* bytes 7..9 stay zero; speed is stored in UCI but unused */
	crc = crc16_zero_padded(frame, 10);
	frame[10] = crc >> 8;
	frame[11] = crc & 0xff;

	syslog(LOG_INFO,
	       "RGB effect %s 0x%02x #%02x%02x%02x #%02x%02x%02x crc %02x%02x",
	       mode, code, c1[0], c1[1], c1[2], c2[0], c2[1], c2[2],
	       frame[10], frame[11]);

	uci_unload(ctx, pkg);
	uci_free_context(ctx);

	return send_rgb_frame(frame, sizeof(frame));
}

static void update_display(void)
{
	struct led_option *o;

	if (num_active <= 0)
		return;

	o = &options[active[0].opt];
	if (!strcmp(display_name, o->name))
		return;

	snprintf(display_name, sizeof(display_name), "%s", o->name);
	syslog(LOG_INFO, "display event %s (cmd %d rgb_cmd %d keep %d)",
	       o->name, o->cmd, o->rgb_cmd, o->keep);

	if (o->rgb_cmd || o->refresh_rgb)
		send_rgb_effect();
	if (o->cmd) {
		if (send_mcu_cmd((uint8_t)o->cmd, 3) < 0)
			syslog(LOG_WARNING, "event %s cmd %d failed",
			       o->name, o->cmd);
	}

	if (o->keep == 2)
		remove_active_index(0);
}

static void handle_event(const char *event);

static void handle_event(const char *event)
{
	struct led_option *o;
	int idx, i;

	/* Events used by the stock/web config interfaces which are not
	 * plain led_combination entries. */
	if (!strcmp(event, "REFRESH_RGB_EFFECT")) {
		send_rgb_effect();
		return;
	}
	if (!strcmp(event, "LED_REFRESH")) {
		led_apply_power_state(true);
		return;
	}

	idx = find_option(event);
	if (idx < 0) {
		syslog(LOG_DEBUG, "ignoring unknown LED event %s", event);
		return;
	}
	o = &options[idx];

	/* Clear active events listed in this event's mutex list. */
	for (i = 0; i < o->num_mutex; i++) {
		if (!strcmp(o->mutex[i], "all")) {
			num_active = 0;
		} else {
			remove_active_name(o->mutex[i]);
		}
	}

	if (o->keep != 0) {
		if (add_active(idx, o->dur) < 0)
			syslog(LOG_WARNING, "too many active LED events");
	}

	update_display();
}

static bool parse_hhmm(const char *str, int *minutes)
{
	int h, m;

	if (!str)
		return false;
	if (sscanf(str, "%d:%d", &h, &m) != 2)
		return false;
	if (h < 0 || h > 24 || m < 0 || m > 59)
		return false;
	if (h == 24 && m != 0)
		return false;
	*minutes = h * 60 + m;
	return true;
}

static int uci_set_value(const char *pkg_name, const char *sec, const char *opt,
			 const char *value)
{
	struct uci_context *ctx;
	struct uci_ptr ptr = {
		.package = pkg_name,
		.section = sec,
		.option = opt,
		.value = value,
	};
	int ret;

	ctx = uci_alloc_context();
	if (!ctx)
		return -1;

	ret = uci_lookup_ptr(ctx, &ptr, NULL, true);
	if (ret == UCI_OK && ptr.s) {
		ret = uci_set(ctx, &ptr);
		if (ret == UCI_OK && ptr.p)
			ret = uci_commit(ctx, &ptr.p, false);
	}
	uci_free_context(ctx);
	return ret;
}

static void led_apply_power_state(bool force)
{
	struct uci_context *ctx;
	struct uci_package *pkg = NULL;
	struct uci_section *sg = NULL, *sn;
	bool had_general = false, have_user_enable = false;
	char v_user[16] = "on", v_cur[16] = "", v_night[16] = "off";
	char v_start[16] = "23:00", v_end[16] = "07:00";
	bool desired_on, night_active = false;
	time_t now;
	struct tm tm;

	ctx = uci_alloc_context();
	if (!ctx)
		return;

	if (uci_load(ctx, "led_settings", &pkg) == UCI_OK) {
		sg = uci_lookup_section(ctx, pkg, "GENERAL");
		sn = uci_lookup_section(ctx, pkg, "NIGHT");

		if (sg) {
			const char *user_enable, *cur_enable;

			had_general = true;
			user_enable = uci_lookup_option_string(ctx, sg,
							       "user_enable");
			cur_enable = uci_lookup_option_string(ctx, sg,
							       "enable");
			if (user_enable) {
				have_user_enable = true;
				snprintf(v_user, sizeof(v_user), "%s",
					 user_enable);
			}
			if (cur_enable)
				snprintf(v_cur, sizeof(v_cur), "%s",
					 cur_enable);
		}
		if (sn) {
			const char *v;

			v = uci_lookup_option_string(ctx, sn, "enable");
			if (v)
				snprintf(v_night, sizeof(v_night), "%s", v);
			v = uci_lookup_option_string(ctx, sn, "time_start");
			if (v)
				snprintf(v_start, sizeof(v_start), "%s", v);
			v = uci_lookup_option_string(ctx, sn, "time_end");
			if (v)
				snprintf(v_end, sizeof(v_end), "%s", v);
		}
		uci_unload(ctx, pkg);
	}
	uci_free_context(ctx);

	/* Stock falls back to GENERAL.enable when user_enable is unset. */
	if (!had_general)
		desired_on = true;
	else if (have_user_enable)
		desired_on = strcmp(v_user, "off") != 0;
	else
		desired_on = strcmp(v_cur, "off") != 0;

	if (!strcmp(v_night, "on")) {
		now = time(NULL);
		localtime_r(&now, &tm);
		/* Ignore the schedule while the clock is unsynchronised. */
		if (tm.tm_year + 1900 >= 2020) {
			int st = 0, et = 0, nowm;

			if (parse_hhmm(v_start, &st) &&
			    parse_hhmm(v_end, &et)) {
				nowm = tm.tm_hour * 60 + tm.tm_min;
				if (st == et)
					night_active = true;
				else if (st < et)
					night_active = (nowm >= st && nowm < et);
				else
					night_active = (nowm >= st || nowm < et);
			}
		}
	}

	if (night_active)
		desired_on = false;

	if (!force && power_known && desired_on == power_on)
		return;

	power_on = desired_on;
	power_known = true;

	syslog(LOG_INFO, "LED power state %s (user %s night %s active %d)",
	       desired_on ? "on" : "off", v_user, v_night, night_active);

	if (desired_on)
		handle_event("GENERAL_ON");
	else
		handle_event("GENERAL_OFF");

	if (strcmp(v_cur, desired_on ? "on" : "off") != 0) {
		if (uci_set_value("led_settings", "GENERAL", "enable",
				  desired_on ? "on" : "off") != 0)
			syslog(LOG_WARNING, "failed to update GENERAL.enable");
	}
}

static bool wifi_interface_up(void)
{
	DIR *dir;
	struct dirent *de;
	bool up = false;

	dir = opendir("/sys/class/net");
	if (!dir)
		return false;

	while ((de = readdir(dir)) != NULL) {
		char path[PATH_MAX], state[32];
		FILE *f;

		if (strncmp(de->d_name, "phy", 3) &&
		    strncmp(de->d_name, "wlan", 4))
			continue;

		snprintf(path, sizeof(path), "/sys/class/net/%s/operstate",
			 de->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fgets(state, sizeof(state), f) &&
		    !strncmp(state, "up", 2))
			up = true;
		fclose(f);
		if (up)
			break;
	}

	closedir(dir);
	return up;
}

static void poll_wifi_state(void)
{
	bool up = wifi_interface_up();

	if (up == wifi_up_state)
		return;

	wifi_up_state = up;
	syslog(LOG_INFO, "wireless state %s", up ? "up" : "down");
	if (up)
		handle_event("WIFI_UP");
	else
		handle_event("WIFI_DOWN");
}

static void maybe_add_combined_event(void)
{
	const char *top;
	bool wifi_down = false;
	int i, idx;

	if (num_active < 2)
		return;

	top = options[active[0].opt].name;
	if (strcmp(top, "INTERNET_DOWN") && strcmp(top, "WAN_DOWN"))
		return;

	for (i = 1; i < num_active; i++) {
		if (!strncmp(options[active[i].opt].name, "WIFI_DOWN", 9)) {
			wifi_down = true;
			break;
		}
	}
	if (!wifi_down || active_has("INTERNET_WIFI_DOWN"))
		return;

	idx = find_option("INTERNET_WIFI_DOWN");
	if (idx < 0)
		return;

	if (idx >= 0)
		add_active(idx, options[idx].dur);
}

static bool expire_active_events(void)
{
	bool changed = false;
	int i = 0;

	while (i < num_active) {
		if (active[i].remaining >= 0) {
			if (active[i].remaining > 0)
				active[i].remaining -= LED_TICK_MS;
			if (active[i].remaining <= 0) {
				remove_active_index(i);
				changed = true;
				continue;
			}
		}
		i++;
	}

	return changed;
}

static void tick_cb(struct uloop_timeout *t)
{
	uloop_timeout_set(t, LED_TICK_MS);
	tick_count++;

	expire_active_events();
	maybe_add_combined_event();
	update_display();

	if (tick_count % LED_POLL_TICKS == 0) {
		poll_wifi_state();
		led_apply_power_state(false);
	}
}

static const struct blobmsg_policy event_policy[] = {
	{ .name = "event", .type = BLOBMSG_TYPE_STRING },
};

static void leds_event_cb(struct ubus_context *ctx,
			  struct ubus_event_handler *ev,
			  const char *type, struct blob_attr *msg)
{
	struct blob_attr *tb[ARRAY_SIZE(event_policy)];

	if (!msg)
		return;

	blobmsg_parse(event_policy, ARRAY_SIZE(event_policy), tb,
		      blob_data(msg), blob_len(msg));

	if (!tb[0]) {
		syslog(LOG_DEBUG, "ubus event without event attr");
		return;
	}

	handle_event(blobmsg_get_string(tb[0]));
}

static int query_mcu_version(void)
{
	uint8_t buf[32];
	uint16_t crc, got;
	char text[31];
	int i, ret;

	if (led_open_i2c() < 0)
		return 1;

	if (send_mcu_cmd(0x20, 3) < 0)
		return 1;

	usleep(1000000);

	memset(buf, 0, sizeof(buf));
	ret = -1;
	for (i = 0; i < 3; i++) {
		if (i2c_read_raw(buf, sizeof(buf)) == 0 && buf[0] != 0xff) {
			ret = 0;
			break;
		}
		usleep(10000);
	}
	if (ret < 0) {
		fprintf(stderr, "no MCU version response\n");
		return 1;
	}

	memcpy(text, buf, 30);
	text[30] = '\0';
	for (i = 0; i < 30; i++)
		if (text[i] == '\0')
			text[i] = ' ';

	crc = crc16_zero_padded(buf, 30);
	got = ((uint16_t)buf[30] << 8) | buf[31];
	printf("MCU version: '%s' crc %04x/%04x%s\n", text, crc, got,
	       crc == got ? "" : " (MISMATCH)");

	return crc == got ? 0 : 1;
}

static int add_initial_event(const char *name)
{
	int idx = find_option(name);

	if (idx < 0) {
		syslog(LOG_WARNING, "initial LED event %s missing", name);
		return -1;
	}

	return add_active(idx, options[idx].dur);
}

int main(int argc, char **argv)
{
	int i, ret;

	openlog("be550v2-ledd", LOG_PID | LOG_CONS, LOG_DAEMON);

	if (argc > 1 && (!strcmp(argv[1], "--version") ||
			 !strcmp(argv[1], "version")))
		return query_mcu_version();

	if (led_open_i2c() < 0) {
		syslog(LOG_ERR, "I2C init failed");
		return 1;
	}

	if (load_event_config() < 0)
		return 1;

	uloop_init();

	ubus_ctx = ubus_connect(NULL);
	if (!ubus_ctx) {
		syslog(LOG_ERR, "failed to connect to ubus");
		return 1;
	}
	ubus_add_uloop(ubus_ctx);

	memset(&leds_handler, 0, sizeof(leds_handler));
	leds_handler.cb = leds_event_cb;
	ret = ubus_register_event_handler(ubus_ctx, &leds_handler, "leds");
	if (ret) {
		syslog(LOG_ERR, "failed to register leds event handler: %d",
		       ret);
		ubus_free(ubus_ctx);
		return 1;
	}

	/* Stock initial_event(): boot animation + disconnected defaults. */
	for (i = 0; i < 3; i++) {
		static const char *initial[] = {
			"REBOOT", "INTERNET_DOWN", "WIFI_DOWN",
		};
		if (find_option(initial[i]) >= 0)
			add_initial_event(initial[i]);
	}

	update_display();
	led_apply_power_state(true);

	tick_timer.cb = tick_cb;
	uloop_timeout_set(&tick_timer, LED_TICK_MS);

	syslog(LOG_INFO, "LED daemon started");
	uloop_run();

	ubus_unregister_event_handler(ubus_ctx, &leds_handler);
	ubus_free(ubus_ctx);
	uloop_done();
	closelog();
	return 0;
}
