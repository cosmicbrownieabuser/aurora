#pragma once

#include "source_state.hpp"

#include <aurora/input.hpp>

#include <cstdint>
#include <vector>

union SDL_Event;

namespace aurora::input::detail {

// `initial` is the controller's state when it connected, so held sticks resample.
InputSource add_gamepad(SDL_JoystickID joystick, std::string_view name, const SourceState& initial);
void remove_gamepad(SDL_JoystickID joystick);
void remap_gamepad(SDL_JoystickID joystick);

void dispatch(InputEvent event, const SDL_Event* raw = nullptr);
const SDL_Event* current_sdl_event();

// Cancels keyboard, mouse and touch in every layer.
void focus_lost();

// Drops every layer and source. Tests only.
void reset();

// Changes with every source added or gone and every controller remapped: what was worked out from the
// sources at one value still holds while it stays the same.
uint64_t source_generation();

// The live sources, as sources() gives them, without building a new list each time. Valid until the next
// change to the sources; from the thread that handles input.
const std::vector<InputSource>& live_sources();

} // namespace aurora::input::detail
