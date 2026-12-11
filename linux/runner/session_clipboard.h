#pragma once

#include <flutter_linux/flutter_linux.h>
#include <gtk/gtk.h>

// Handles the shared desktop runner clipboard methods.
bool HandleSessionClipboard(GtkWindow* window, FlMethodCall* call);
