#pragma once

// Implemented in main.cpp. Exposed so a completed cloud operation can honor
// the sleep action that originally closed the Writer session.
void enterDeepSleep(bool fromTimeout = false);
