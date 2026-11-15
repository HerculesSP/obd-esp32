#pragma once
struct Preferences { float f = 1.0f; void begin(const char *, bool) {} float getFloat(const char *, float d) { return f == 1.0f ? d : f; } void putFloat(const char *, float v) { f = v; } };
