/* Absolute pointer control over the Wayland virtual pointer protocol.
 *
 * Hyprland advertises zwlr_virtual_pointer_manager_v1, which lets a client
 * place the pointer at an absolute position in an output's coordinate frame
 * without needing root, uinput, or an X server. That is what lets this app
 * steer the real cursor.
 *
 * The protocol XML is generated into wlr-virtual-pointer-unstable-v1-code.{h,c}
 * by bin/build; see src/wayland-pointer.cpp for the client side.
 */
#pragma once

#include <QString>

#include <wayland-client.h>

#include "wlr-virtual-pointer-unstable-v1-code.h"

class WaylandPointer {
public:
    WaylandPointer();
    ~WaylandPointer();

    // Connect to the compositor and create a virtual pointer.
    // Returns false and fills error on failure.
    bool start(QString *error);

    // Move the pointer to an absolute position inside the output frame.
    // x in [0, width), y in [0, height).
    void moveAbsolute(int x, int y, int width, int height);

    bool isReady() const { return ready_; }

private:
    static void registryGlobal(void *data, struct wl_registry *registry,
                               uint32_t name, const char *interface, uint32_t version);
    static void registryGlobalRemove(void *data, struct wl_registry *registry, uint32_t name);

    struct wl_display *display_ = nullptr;
    struct wl_registry *registry_ = nullptr;
    struct zwlr_virtual_pointer_manager_v1 *manager_ = nullptr;
    struct zwlr_virtual_pointer_v1 *pointer_ = nullptr;
    bool ready_ = false;
};
