#pragma once

#include "app.h"

HGLOBAL Payload_MakeHDropFromSelection(const AppState *s, int start_index);

HGLOBAL Payload_MakeUnicodeTextFromSelectionText(const AppState *s, int start_index);

HGLOBAL Payload_MakeUnicodeTextFromSelectionFilesOrText(const AppState *s, int start_index);
