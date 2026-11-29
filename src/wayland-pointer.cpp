#include "wayland-pointer.h"

#include <QString>

#include <cstring>

WaylandPointer::WaylandPointer() = default;

WaylandPointer::~WaylandPointer() {
    if (pointer_)
        zwlr_virtual_pointer_v1_destroy(pointer_);
    if (manager_)
        zwlr_virtual_pointer_manager_v1_destroy(manager_);
    if (registry_)
        wl_registry_destroy(registry_);
    if (display_)
        wl_display_disconnect(display_);
}

void WaylandPointer::registryGlobal(void *data, struct wl_registry *registry,
                                    uint32_t name, const char *interface, uint32_t version) {
    auto *self = static_cast<WaylandPointer *>(data);
    if (std::strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name) == 0) {
        // Version 1 is enough: absolute motion has been in the protocol since
        // the start and later versions only add relative motion refinements.
        self->manager_ = static_cast<zwlr_virtual_pointer_manager_v1 *>(
            wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, 1));
    }
}

void WaylandPointer::registryGlobalRemove(void *data, struct wl_registry *registry, uint32_t name) {
}

bool WaylandPointer::start(QString *error) {
    display_ = wl_display_connect(nullptr);
    if (!display_) {
        *error = QStringLiteral("cannot connect to the Wayland display");
        return false;
    }

    registry_ = wl_display_get_registry(display_);
    static const wl_registry_listener listener = {registryGlobal, registryGlobalRemove};
    wl_registry_add_listener(registry_, &listener, this);
    wl_display_roundtrip(display_);

    if (!manager_) {
        *error = QStringLiteral("this compositor does not offer the virtual pointer protocol");
        return false;
    }

    // A null surface is allowed: the virtual pointer is not attached to any
    // surface, it only injects motion events into the compositor.
    pointer_ = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(manager_, nullptr);
    if (!pointer_) {
        *error = QStringLiteral("the compositor refused to create a virtual pointer");
        return false;
    }

    wl_display_roundtrip(display_);
    ready_ = true;
    return true;
}

void WaylandPointer::moveAbsolute(int x, int y, int width, int height) {
    if (!ready_)
        return;

    // The protocol takes unsigned coordinates inside the output frame, with
    // the extent describing the full output size in logical pixels.
    zwlr_virtual_pointer_v1_motion_absolute(pointer_, 0,
                                             static_cast<uint32_t>(x),
                                             static_cast<uint32_t>(y),
                                             static_cast<uint32_t>(width),
                                             static_cast<uint32_t>(height));

    // Flush without a full roundtrip: we are moving the pointer many times a
    // second and must not block on the compositor's replies.
    wl_display_flush(display_);
}
