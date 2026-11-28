#include "input.h"

#include <cstring>

// The console's touchpad coordinate space.
static const float TOUCH_W = 1919.0f;
static const float TOUCH_H = 1079.0f;

Input::Input()
{
	SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
	SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
	SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1");
	SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
	SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
}

Input::~Input()
{
	clear_triggers();
	for(Pad &p : pads)
		SDL_GameControllerClose(p.gc);
}

void Input::open(int index)
{
	if(!SDL_IsGameController(index))
		return;
	SDL_GameController *gc = SDL_GameControllerOpen(index);
	if(!gc)
		return;
	SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
	if(find(id))
	{
		SDL_GameControllerClose(gc);
		return;
	}
	Pad p;
	p.gc = gc;
	p.id = id;
	chiaki_controller_state_set_idle(&p.st);
	chiaki_orientation_tracker_init(&p.orient);
	chiaki_accel_new_zero_set_inactive(&p.accel_zero, false);
	if(SDL_GameControllerHasSensor(gc, SDL_SENSOR_GYRO) && SDL_GameControllerHasSensor(gc, SDL_SENSOR_ACCEL))
	{
		SDL_GameControllerSetSensorEnabled(gc, SDL_SENSOR_GYRO, SDL_TRUE);
		SDL_GameControllerSetSensorEnabled(gc, SDL_SENSOR_ACCEL, SDL_TRUE);
		p.motion = true;
	}
	pads.push_back(p);
}

void Input::close(SDL_JoystickID id)
{
	for(size_t i = 0; i < pads.size(); i++)
		if(pads[i].id == id)
		{
			SDL_GameControllerClose(pads[i].gc);
			pads.erase(pads.begin() + i);
			return;
		}
}

Input::Pad *Input::find(SDL_JoystickID id)
{
	for(Pad &p : pads)
		if(p.id == id)
			return &p;
	return nullptr;
}

void Input::handle_event(const SDL_Event &e)
{
	switch(e.type)
	{
		case SDL_CONTROLLERDEVICEADDED:
			open(e.cdevice.which);
			break;
		case SDL_CONTROLLERDEVICEREMOVED:
			close(e.cdevice.which);
			break;
		case SDL_CONTROLLERTOUCHPADDOWN:
		case SDL_CONTROLLERTOUCHPADMOTION:
		case SDL_CONTROLLERTOUCHPADUP:
		{
			Pad *p = find(e.ctouchpad.which);
			if(!p)
				break;
			int finger = e.ctouchpad.finger;
			uint16_t x = (uint16_t)(SDL_clamp(e.ctouchpad.x, 0.0f, 1.0f) * TOUCH_W);
			uint16_t y = (uint16_t)(SDL_clamp(e.ctouchpad.y, 0.0f, 1.0f) * TOUCH_H);
			auto it = p->touches.find(finger);
			if(e.type == SDL_CONTROLLERTOUCHPADUP)
			{
				if(it != p->touches.end())
				{
					chiaki_controller_state_stop_touch(&p->st, (uint8_t)it->second);
					p->touches.erase(it);
				}
			}
			else if(it == p->touches.end())
			{
				int8_t tid = chiaki_controller_state_start_touch(&p->st, x, y);
				if(tid >= 0)
					p->touches[finger] = tid;
			}
			else
				chiaki_controller_state_set_touch_pos(&p->st, (uint8_t)it->second, x, y);
			break;
		}
		case SDL_CONTROLLERSENSORUPDATE:
		{
			Pad *p = find(e.csensor.which);
			if(!p || !p->motion)
				break;
			uint32_t ts = e.csensor.timestamp * 1000;
			if(e.csensor.sensor == SDL_SENSOR_ACCEL)
			{
				float ax = e.csensor.data[0] / SDL_STANDARD_GRAVITY;
				float ay = e.csensor.data[1] / SDL_STANDARD_GRAVITY;
				float az = e.csensor.data[2] / SDL_STANDARD_GRAVITY;
				chiaki_orientation_tracker_update(&p->orient, p->st.gyro_x, p->st.gyro_y, p->st.gyro_z,
					ax, ay, az, &p->accel_zero, false, ts);
			}
			else if(e.csensor.sensor == SDL_SENSOR_GYRO)
			{
				chiaki_orientation_tracker_update(&p->orient, e.csensor.data[0], e.csensor.data[1], e.csensor.data[2],
					p->st.accel_x, p->st.accel_y, p->st.accel_z, &p->accel_zero, true, ts);
			}
			chiaki_orientation_tracker_apply_to_controller_state(&p->orient, &p->st);
			break;
		}
		default:
			break;
	}
}

static uint8_t trigger(Sint16 v)
{
	return v <= 0 ? 0 : (uint8_t)(v >> 7);
}

void Input::refresh()
{
	static const struct { SDL_GameControllerButton b; uint32_t c; } MAP[] = {
		{SDL_CONTROLLER_BUTTON_A, CHIAKI_CONTROLLER_BUTTON_CROSS},
		{SDL_CONTROLLER_BUTTON_B, CHIAKI_CONTROLLER_BUTTON_MOON},
		{SDL_CONTROLLER_BUTTON_X, CHIAKI_CONTROLLER_BUTTON_BOX},
		{SDL_CONTROLLER_BUTTON_Y, CHIAKI_CONTROLLER_BUTTON_PYRAMID},
		{SDL_CONTROLLER_BUTTON_DPAD_LEFT, CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT},
		{SDL_CONTROLLER_BUTTON_DPAD_RIGHT, CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT},
		{SDL_CONTROLLER_BUTTON_DPAD_UP, CHIAKI_CONTROLLER_BUTTON_DPAD_UP},
		{SDL_CONTROLLER_BUTTON_DPAD_DOWN, CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN},
		{SDL_CONTROLLER_BUTTON_LEFTSHOULDER, CHIAKI_CONTROLLER_BUTTON_L1},
		{SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, CHIAKI_CONTROLLER_BUTTON_R1},
		{SDL_CONTROLLER_BUTTON_LEFTSTICK, CHIAKI_CONTROLLER_BUTTON_L3},
		{SDL_CONTROLLER_BUTTON_RIGHTSTICK, CHIAKI_CONTROLLER_BUTTON_R3},
		{SDL_CONTROLLER_BUTTON_START, CHIAKI_CONTROLLER_BUTTON_OPTIONS},
		{SDL_CONTROLLER_BUTTON_BACK, CHIAKI_CONTROLLER_BUTTON_SHARE},
		{SDL_CONTROLLER_BUTTON_GUIDE, CHIAKI_CONTROLLER_BUTTON_PS},
		{SDL_CONTROLLER_BUTTON_TOUCHPAD, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD},
		{SDL_CONTROLLER_BUTTON_MISC1, CHIAKI_CONTROLLER_BUTTON_SHARE}, // Xbox Series "Share"
	};
	for(Pad &p : pads)
	{
		uint32_t buttons = 0;
		for(auto &m : MAP)
			if(SDL_GameControllerGetButton(p.gc, m.b))
				buttons |= m.c;
		p.st.buttons = buttons;
		p.st.left_x = SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_LEFTX);
		p.st.left_y = SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_LEFTY);
		p.st.right_x = SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_RIGHTX);
		p.st.right_y = SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_RIGHTY);
		p.st.l2_state = trigger(SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT));
		p.st.r2_state = trigger(SDL_GameControllerGetAxis(p.gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT));
	}
}

void Input::keyboard_state(ChiakiControllerState &kb) const
{
	chiaki_controller_state_set_idle(&kb);
	const Uint8 *k = SDL_GetKeyboardState(nullptr);
	// Left stick WASD, right stick arrow keys, d-pad TFGH,
	// I/J/K/L = triangle/square/cross/circle (diamond under the right hand).
	static const struct { SDL_Scancode s; uint32_t c; } KEYS[] = {
		{SDL_SCANCODE_K, CHIAKI_CONTROLLER_BUTTON_CROSS},
		{SDL_SCANCODE_SPACE, CHIAKI_CONTROLLER_BUTTON_CROSS},
		{SDL_SCANCODE_L, CHIAKI_CONTROLLER_BUTTON_MOON},
		{SDL_SCANCODE_J, CHIAKI_CONTROLLER_BUTTON_BOX},
		{SDL_SCANCODE_I, CHIAKI_CONTROLLER_BUTTON_PYRAMID},
		{SDL_SCANCODE_F, CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT},
		{SDL_SCANCODE_H, CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT},
		{SDL_SCANCODE_T, CHIAKI_CONTROLLER_BUTTON_DPAD_UP},
		{SDL_SCANCODE_G, CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN},
		{SDL_SCANCODE_Q, CHIAKI_CONTROLLER_BUTTON_L1},
		{SDL_SCANCODE_E, CHIAKI_CONTROLLER_BUTTON_R1},
		{SDL_SCANCODE_X, CHIAKI_CONTROLLER_BUTTON_L3},
		{SDL_SCANCODE_C, CHIAKI_CONTROLLER_BUTTON_R3},
		{SDL_SCANCODE_RETURN, CHIAKI_CONTROLLER_BUTTON_OPTIONS},
		{SDL_SCANCODE_BACKSPACE, CHIAKI_CONTROLLER_BUTTON_SHARE},
		{SDL_SCANCODE_HOME, CHIAKI_CONTROLLER_BUTTON_PS},
		{SDL_SCANCODE_P, CHIAKI_CONTROLLER_BUTTON_PS},
		{SDL_SCANCODE_TAB, CHIAKI_CONTROLLER_BUTTON_TOUCHPAD},
	};
	for(auto &m : KEYS)
		if(k[m.s])
			kb.buttons |= m.c;
	auto axis = [&](SDL_Scancode neg, SDL_Scancode pos) -> int16_t {
		int v = (k[pos] ? 32767 : 0) - (k[neg] ? 32767 : 0);
		return (int16_t)v;
	};
	kb.left_x = axis(SDL_SCANCODE_A, SDL_SCANCODE_D);
	kb.left_y = axis(SDL_SCANCODE_W, SDL_SCANCODE_S);
	kb.right_x = axis(SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT);
	kb.right_y = axis(SDL_SCANCODE_UP, SDL_SCANCODE_DOWN);
	kb.l2_state = k[SDL_SCANCODE_1] ? 255 : 0;
	kb.r2_state = k[SDL_SCANCODE_3] ? 255 : 0;
}

ChiakiControllerState Input::state() const
{
	ChiakiControllerState out;
	chiaki_controller_state_set_idle(&out);
	for(const Pad &p : pads)
	{
		ChiakiControllerState a = out, b = p.st;
		chiaki_controller_state_or(&out, &a, &b);
	}
	if(keyboard_enabled)
	{
		ChiakiControllerState kb, a = out;
		keyboard_state(kb);
		chiaki_controller_state_or(&out, &a, &kb);
	}
	return out;
}

std::string Input::pad_name() const
{
	if(pads.empty())
		return {};
	const char *n = SDL_GameControllerName(pads[0].gc);
	return n ? n : "Controller";
}

bool Input::pad_is_dualsense() const
{
	for(const Pad &p : pads)
		if(SDL_GameControllerGetType(p.gc) == SDL_CONTROLLER_TYPE_PS5)
			return true;
	return false;
}

bool Input::menu_combo()
{
	bool held = false;
	for(const Pad &p : pads)
		held |= SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_BACK) && SDL_GameControllerGetButton(p.gc, SDL_CONTROLLER_BUTTON_START);
	Uint32 now = SDL_GetTicks();
	if(!held)
	{
		combo_since = 0;
		combo_fired = false;
		return false;
	}
	if(!combo_since)
		combo_since = now;
	if(!combo_fired && now - combo_since > 1000)
	{
		combo_fired = true;
		return true;
	}
	return false;
}

void Input::rumble(uint8_t left, uint8_t right)
{
	for(Pad &p : pads)
		SDL_GameControllerRumble(p.gc, (Uint16)(left * 257), (Uint16)(right * 257), 5000);
}

// The DualSense output report, as SDL passes it through. Only the bytes the
// adaptive triggers need are set; everything else stays as SDL keeps it.
void Input::trigger_effects(uint8_t type_left, const uint8_t left[10], uint8_t type_right, const uint8_t right[10])
{
	uint8_t report[47] = {};
	report[0] = 0x04 | 0x08;   // enable: right trigger, left trigger
	report[10] = type_right;   // right trigger effect, 11 bytes
	memcpy(report + 11, right, 10);
	report[21] = type_left;    // left trigger effect, 11 bytes
	memcpy(report + 22, left, 10);
	for(Pad &p : pads)
		if(SDL_GameControllerGetType(p.gc) == SDL_CONTROLLER_TYPE_PS5)
			SDL_GameControllerSendEffect(p.gc, report, sizeof(report));
}

void Input::clear_triggers()
{
	uint8_t off[10] = {};
	trigger_effects(0x05, off, 0x05, off);
}

void Input::set_led(uint8_t r, uint8_t g, uint8_t b)
{
	for(Pad &p : pads)
		if(SDL_GameControllerHasLED(p.gc))
			SDL_GameControllerSetLED(p.gc, r, g, b);
}
