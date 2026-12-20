#pragma once

#include <stdbool.h>

/* Loads the dev API token from CONFIG_DIDA365_API_TOKEN into NVS and exposes
 * the active token. OAuth (final firmware) will store its token the same way. */
void dida_auth_init(void);
bool dida_auth_has_token(void);
const char *dida_auth_token(void);
bool dida_auth_set_token(const char *token);
