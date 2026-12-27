#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool stratus_auth_certificate(const uint8_t *data,size_t len);
bool stratus_auth_verify(const uint8_t challenge[20],const uint8_t *data,size_t len);
void stratus_auth_reset(void);
