#ifndef SYSTEM_I18N_I18N_H
#define SYSTEM_I18N_I18N_H


const char* tr(const char* id);


int i18n_set_locale(const char* name);
const char* i18n_locale_name(void);
int i18n_locale_is(const char* name);


void i18n_load(void);
int i18n_save_user(void);
int i18n_save_system(void);
/* Switch the keyboard layout to the current language's default and record
 * it in /etc/keymap. */
void i18n_apply_keymap(void);

#endif
