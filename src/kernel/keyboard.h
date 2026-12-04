#ifndef KEYBOARD_H
#define KEYBOARD_H

#include "types.h"


uint32_t kbd_scancode_to_ascii(uint8_t scancode);
uint8_t kbd_get_caps_lock(void);
uint8_t kbd_shift_held(void);
uint8_t kbd_modifiers(void);
int keyboard_load_file(const char* path);
int keyboard_load_layout(const char* name);
void keyboard_load_system(void);

#endif