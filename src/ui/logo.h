#pragma once
#include <windows.h>

#include <vector>

// The wordmark `high` pixels high: premultiplied BGRA, `wide` pixels to a row. Empty if it can't be read.
std::vector<BYTE> wordmarkPixels(int high, int& wide);

// Makes room at the top of a message box and puts the wordmark there. The picture is the caller's to delete once the box is closed.
HBITMAP addWordmark(HWND box);
