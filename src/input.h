// Gamepads (DualSense, DualShock 4, Xbox, anything SDL knows) and the keyboard,
// turned into the controller state the console expects.
#pragma once

#include <chiaki/controller.h>
#include <chiaki/orientation.h>
#include <SDL.h>

#include <map>
#include <string>
#include <vector>

class Input
{
public:
	Input();
	~Input();

	void handle_event(const SDL_Event &e);
	// Reads buttons and sticks of every pad; call once per frame.
	void refresh();

	// The combined state of every pad (plus the keyboard if it is enabled).
	ChiakiControllerState state() const;
	bool keyboard_enabled = false;

	bool any_pad() const { return !pads.empty(); }
	std::string pad_name() const;
	bool pad_is_dualsense() const;

	// Create + Options held together for a second: opens the stream menu.
	// Returns true once per hold.
	bool menu_combo();

	// Feedback from the console.
	void rumble(uint8_t left, uint8_t right);
	void trigger_effects(uint8_t type_left, const uint8_t left[10], uint8_t type_right, const uint8_t right[10]);
	void clear_triggers();
	void set_led(uint8_t r, uint8_t g, uint8_t b);

private:
	struct Pad
	{
		SDL_GameController *gc = nullptr;
		SDL_JoystickID id = -1;
		ChiakiControllerState st;
		ChiakiOrientationTracker orient;
		ChiakiAccelNewZero accel_zero;
		bool motion = false;
		std::map<int, int8_t> touches; // SDL finger -> console touch id
	};
	void open(int device_index);
	void close(SDL_JoystickID id);
	Pad *find(SDL_JoystickID id);
	void keyboard_state(ChiakiControllerState &kb) const;

	std::vector<Pad> pads;
	Uint32 combo_since = 0;
	bool combo_fired = false;
};
