/* Changed in December 2026 to run Stremio on the Switch 2. */
/* input.c - touch, controllers, Joy-Con mice, keyboards and the system's keyboard. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "nx.h"
#include "input.h"
#include "picture.h"
#include "wl.h"

/* The on-screen keyboard. */
static int ask_text(const char *guide, const char *initial, char *out, size_t room)
{
	SwkbdConfig keyboard;
	Result rc = swkbdCreate(&keyboard, 0);

	out[0] = 0;
	if (R_FAILED(rc))
		return 0;
	swkbdConfigMakePresetDefault(&keyboard);
	swkbdConfigSetGuideText(&keyboard, guide);
	swkbdConfigSetInitialText(&keyboard, initial);
	rc = swkbdShow(&keyboard, out, room);
	swkbdClose(&keyboard);
	return R_SUCCEEDED(rc) && out[0];
}

int host_ask_text(char *text, size_t room)
{
	char initial[512];

	snprintf(initial, sizeof(initial), "%s", text);
	return ask_text("Text", initial, text, room);
}

/* What host_input() still has to give, when one look at the pad makes more
 * than one thing. */
#define QUEUED 64
static struct input queued[QUEUED];
static int queue_head, queue_count;

static void push(int type, int x, int y)
{
	struct input *q;

	if (queue_count == QUEUED)
		return;
	q = &queued[(queue_head + queue_count++) % QUEUED];
	q->type = type;
	q->x = x;
	q->y = y;
	q->finger = 0;
}

static void push_touch(int type, int finger, int x, int y)
{
	push(type, x, y);
	if (queue_count)
		queued[(queue_head + queue_count - 1) % QUEUED].finger = finger;
}

/*
 * A keyboard on the console (USB, or one a tool says is there): its keys go
 * to the window as they are, by their Linux numbers, the modifiers with them
 * (wl.c tells the client which are held). HID usage to Linux key: the table
 * of Linux's hid-input.c, up to the keypad, then the modifiers.
 */
static const unsigned char hid_keys[0x70] = {
	  0,  0,  0,  0, 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38,
	 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44,  2,  3,
	  4,  5,  6,  7,  8,  9, 10, 11, 28,  1, 14, 15, 57, 12, 13, 26,
	 27, 43, 43, 39, 40, 41, 51, 52, 53, 58, 59, 60, 61, 62, 63, 64,
	 65, 66, 67, 68, 87, 88, 99, 70,119,110,102,104,111,107,109,106,
	105,108,103, 69, 98, 55, 74, 78, 96, 79, 80, 81, 75, 76, 77, 71,
	 72, 73, 82, 83, 86,127,116,117,183,184,185,186,187,188,189,190,
};
static const unsigned char hid_modifier_keys[8] = { 29, 42, 56, 125, 97, 54, 100, 126 };

static void keyboard_poll(void)
{
	static u64 was[4];
	static int ready;
	HidKeyboardState state;
	u64 keys[4];

	if (!ready) {
		hidInitializeKeyboard();
		ready = 1;
	}
	if (!hidGetKeyboardStates(&state, 1))
		return;
	memcpy(keys, state.keys, sizeof(keys));
	/* The modifiers held, also when only said apart from the keys. */
	if (state.modifiers & HidKeyboardModifier_Control)
		keys[3] |= 1ULL << (0xe0 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_Shift)
		keys[3] |= 1ULL << (0xe1 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_LeftAlt)
		keys[3] |= 1ULL << (0xe2 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_Gui)
		keys[3] |= 1ULL << (0xe3 - 0xc0);
	if (state.modifiers & HidKeyboardModifier_RightAlt)
		keys[3] |= 1ULL << (0xe6 - 0xc0);
	/* Modifiers down first and up last, so that they are held around the
	 * keys that came with them. */
	for (int pass = 0; pass < 3; pass++)
		for (int usage = 4; usage < 256; usage++) {
			int modifier = usage >= 0xe0 && usage <= 0xe7;
			int now = (int)(keys[usage / 64] >> (usage % 64)) & 1;
			int before = (int)(was[usage / 64] >> (usage % 64)) & 1;
			int key = modifier ? hid_modifier_keys[usage - 0xe0] : usage < 0x70 ? hid_keys[usage] : 0;
			/* 0: modifiers down, 1: the other keys, 2: modifiers up */
			int its_pass = !modifier ? 1 : now ? 0 : 2;

			if (now == before || !key || pass != its_pass)
				continue;
			push(now ? INPUT_KEY_DOWN : INPUT_KEY_UP, key, 0);
		}
	memcpy(was, keys, sizeof(was));
}

/*
 * The Joy-Con 2 as a mouse (libounce's PadPointer): slid on a table, its
 * sensor moves the pointer, its L/ZL or R/ZR click (left, and right or
 * middle if the system says so) and its stick is the wheel. The system
 * reports a Joy-Con as a pointer even in the hand, so the mouse is in use
 * once it has really moved (MOUSE_START units), and until it has done
 * nothing for MOUSE_IDLE_NS; meanwhile L, R, ZL and ZR are its buttons and
 * not the app's keys. Positions are in the window's units (wl.h).
 */
#define MOUSE_START 6
#define MOUSE_IDLE_NS 3000000000ULL

static PadPointer joycon;
static int joycon_state;      /* 0 not yet, 1 ready, -1 none */
static u64 joycon_last;       /* when it last moved or clicked, in use */
static u32 joycon_held;       /* the buttons the page was told are down */

static int joycon_mouse(PadState *pad, u64 now)
{
	static int travel;
	static u64 travel_since;
	static int said;
	static const struct { u32 bit; int code; } buttons[] = {
		{ HidMouseButton_Left, 0x110 }, { HidMouseButton_Right, 0x111 }, { HidMouseButton_Middle, 0x112 },
	};
	int moved, in_use;

	if (!joycon_state) {
		Result rc = padPointerInitialize(&joycon, WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT);

		joycon_state = R_SUCCEEDED(rc) ? 1 : -1;
		host_log("gx: Joy-Con mouse: %s (%#x)\n", joycon_state > 0 ? "ready" : "none", rc);
	}
	if (joycon_state < 0)
		return 0;
	padPointerUpdate(&joycon, pad);
	if (!joycon.active)
		return 0;
	moved = abs(joycon.delta_x) + abs(joycon.delta_y);
	in_use = joycon_last && armTicksToNs(now - joycon_last) < MOUSE_IDLE_NS;
	if (!in_use && moved) {
		/* Out of use: enough of a slide, and not a tremble in the hand. */
		if (armTicksToNs(now - travel_since) > 300000000ULL)
			travel = 0;
		if (!travel)
			travel_since = now;
		travel += moved;
		if (travel >= MOUSE_START) {
			in_use = 1;
			travel = 0;
			if (said < 3 && ++said)
				host_log("gx: Joy-Con mouse in use (%s)\n",
					 joycon.side == PadPointerSide_Left ? "left" : "right");
		}
	}
	if (!in_use) {
		/* Out of use, what it held is let go. */
		for (unsigned i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
			if (joycon_held & buttons[i].bit)
				push(INPUT_BUTTON, buttons[i].code, 0);
		joycon_held = 0;
		return 0;
	}
	if (moved || joycon.wheel_delta_y || joycon.buttons_cur != joycon_held)
		joycon_last = now;
	if (moved) {
		push(INPUT_MOTION, joycon.delta_x, joycon.delta_y);
	}
	if (joycon.wheel_delta_y) {
		/* A step of the stick is a notch of a wheel (53 pixels, as
		 * keys.h's wheel); the system may count in 120ths of one. */
		int w = joycon.wheel_delta_y, notches = abs(w) >= 120 ? w / 120 : w;
		static int wheel_said;

		if (wheel_said < 4 && ++wheel_said)
			host_log("gx: Joy-Con mouse: wheel %d\n", w);
		if (notches)
			push(INPUT_SCROLL, 0, -notches * 53);
	}
	for (unsigned i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++)
		if ((joycon.buttons_cur ^ joycon_held) & buttons[i].bit) {
			push(INPUT_BUTTON, buttons[i].code, !!(joycon.buttons_cur & buttons[i].bit));
		}
	joycon_held = joycon.buttons_cur;
	return 1;
}

/* The arrow key the left stick is pushed to, as Android makes one of a game
 * controller's stick; the one it is at stays until the stick is well back. */
static int stick_arrow(PadState *pad)
{
	static int at;
	HidAnalogStickState s = padGetStickPos(pad, 0);
	int along = at == 103 ? s.y : at == 108 ? -s.y : at == 105 ? -s.x : at == 106 ? s.x : 0;

	if (along > 10000)
		return at;
	if (abs(s.x) < 16384 && abs(s.y) < 16384)
		at = 0;
	else if (abs(s.x) > abs(s.y))
		at = s.x > 0 ? 106 : 105;
	else
		at = s.y > 0 ? 103 : 108;
	return at;
}

/* The pad as a TV's remote control (-T), for apps that know no pointer: the
 * arrows, OK and Back, and the keys of a player. The last key pressed counts,
 * for as long as it is held (wl.c repeats it). */
static void tv_buttons(PadState *pad, u64 down, struct input *in)
{
	static const struct { u64 buttons; int key; } keys[] = {
		{ HidNpadButton_Up, 103 },
		{ HidNpadButton_Down, 108 },
		{ HidNpadButton_Left, 105 },
		{ HidNpadButton_Right, 106 },
		{ HidNpadButton_L | HidNpadButton_ZL, 168 },   /* rewind */
		{ HidNpadButton_R | HidNpadButton_ZR, 208 },   /* fast forward */
		{ HidNpadButton_A, 28 },   /* OK: held, it opens a menu */
	};
	static unsigned were;
	static int held;
	u64 buttons = padGetButtons(pad);
	int stick = stick_arrow(pad), pressed = 0, released = 0;

	for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		int on = (buttons & keys[i].buttons) || stick == keys[i].key;

		if (on && !(were & 1U << i))
			pressed = keys[i].key;
		if (!on && held == keys[i].key)
			released = 1;
		were = on ? were | 1U << i : were & ~(1U << i);
	}
	if (held && (pressed || released)) {
		push(INPUT_KEY_UP, held, 0);
		held = 0;
	}
	if (pressed) {
		push(INPUT_KEY_DOWN, pressed, 0);
		held = pressed;
	}
	if (held)   /* it goes on repeating, and the stick is no button */
		nx_button_until = host_now_ns() + BUTTON_BOOST_NS;
	if (down & HidNpadButton_B) {
		in->type = INPUT_KEY;
		in->x = 1;   /* Escape */
	} else if ((down & HidNpadButton_Plus) && !picture_placed()) {
		/* It quits, as in other homebrew; with a player open it is one of its keys. */
		__atomic_store_n(&nx_quit_wanted, 1, __ATOMIC_SEQ_CST);
	} else if (down & (HidNpadButton_X | HidNpadButton_Plus)) {
		in->type = INPUT_KEY;
		in->x = 164;   /* play or pause */
	}
}

static int poll_input(struct input *in)
{
	static PadState pad;
	static int ready, touch_scaled;
	HidTouchScreenState touch = { 0 };
	u64 down, now = armGetSystemTick();

	if (!ready) {
		padInitializeAny(&pad);
		/* its touches in the window's pixels */
		Result rc = hidSetTouchScreenOutputRanges(WL_SCREEN_WIDTH, WL_SCREEN_HEIGHT);

		touch_scaled = R_SUCCEEDED(rc);
		if (!touch_scaled)
			host_log("gx: the touch screen keeps its own pixels (0x%x)\n", rc);
		hidInitializeTouchScreen();
		ready = 1;
	}
	memset(in, 0, sizeof(*in));
	/* The fingers on the touch screen, each told apart (two make a pinch). */
	{
		static struct {
			int used, x, y;
			u32 id;
		} fingers[WL_FINGERS];
		int count = hidGetTouchScreenStates(&touch, 1) ? (int)touch.count : 0, any = 0;
		int xs[16], ys[16];

		if (count > 16)
			count = 16;
		for (int i = 0; i < count; i++) {
			xs[i] = touch.touches[i].x;
			ys[i] = touch.touches[i].y;
			/* In its own pixels, it is not known for every program
			 * whether those are 1280 x 720, as on the Switch, or
			 * 1920 x 1080: a touch past 1280 or 720 says. */
			if (!touch_scaled) {
				static int touch_width = 1280, touch_height = 720;

				if (xs[i] >= touch_width || ys[i] >= touch_height) {
					touch_width = 1920;
					touch_height = 1080;
					host_log("gx: the touch screen is in 1920 x 1080 pixels\n");
				}
				xs[i] = xs[i] * WL_SCREEN_WIDTH / touch_width;
				ys[i] = ys[i] * WL_SCREEN_HEIGHT / touch_height;
			}
		}
		for (int f = 0; f < WL_FINGERS; f++)
			any |= fingers[f].used;
		/* Lifted. */
		for (int f = 0; f < WL_FINGERS; f++) {
			int still = 0;

			for (int i = 0; i < count && fingers[f].used; i++)
				still |= touch.touches[i].finger_id == fingers[f].id;
			if (fingers[f].used && !still) {
				fingers[f].used = 0;
				push_touch(INPUT_TOUCH_UP, f, fingers[f].x, fingers[f].y);
			}
		}
		/* Put down, or moved. */
		for (int i = 0; i < count; i++) {
			int f = -1;

			for (int j = 0; j < WL_FINGERS && f < 0; j++)
				if (fingers[j].used && fingers[j].id == touch.touches[i].finger_id)
					f = j;
			if (f < 0) {
				for (int j = 0; j < WL_FINGERS && f < 0; j++)
					if (!fingers[j].used)
						f = j;
				if (f < 0)
					continue;   /* more fingers than are told apart */
				fingers[f].used = 1;
				fingers[f].id = touch.touches[i].finger_id;
				fingers[f].x = xs[i];
				fingers[f].y = ys[i];
				push_touch(INPUT_TOUCH_DOWN, f, xs[i], ys[i]);
			} else if (abs(xs[i] - fingers[f].x) + abs(ys[i] - fingers[f].y) >= 2) {
				fingers[f].x = xs[i];
				fingers[f].y = ys[i];
				push_touch(INPUT_TOUCH_MOVE, f, xs[i], ys[i]);
			}
		}
		/* The pad is not looked at while fingers are down. */
		if (count || any)
			return 0;
	}

	keyboard_poll();
	padUpdate(&pad);
	down = padGetButtonsDown(&pad);
	if (down)
		nx_button_until = host_now_ns() + BUTTON_BOOST_NS;
	/* A Joy-Con slid as a mouse: its triggers are its buttons. */
	if (joycon_mouse(&pad, now))
		down &= ~(HidNpadButton_L | HidNpadButton_R | HidNpadButton_ZL | HidNpadButton_ZR);
	tv_buttons(&pad, down, in);
	return in->type != INPUT_NONE;
}

int host_input(struct input *in)
{
	nx_tick();
	if (!queue_count && poll_input(in))
		return 1;
	if (!queue_count)
		return 0;
	*in = queued[queue_head];
	queue_head = (queue_head + 1) % QUEUED;
	queue_count--;
	return 1;
}
