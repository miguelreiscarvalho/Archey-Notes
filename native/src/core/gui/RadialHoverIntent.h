#pragma once
#include <functional>
#include <utility>
#include <glib.h>

namespace xoj::radial {
// A pending hover belongs to the menu, never to a widget that may be rebuilt.
class HoverIntent {
public:
    HoverIntent() = default;
    HoverIntent(const HoverIntent&) = delete;
    HoverIntent& operator=(const HoverIntent&) = delete;
    ~HoverIntent() { cancel(); }
    void cancel() {
        if (source) { g_source_remove(source); source = 0; }
        callback = {};
    }
    void schedule(std::function<void()> next, guint delay = 220) {
        cancel(); callback = std::move(next);
        source = g_timeout_add(delay, +[](gpointer data) -> gboolean {
            auto* self = static_cast<HoverIntent*>(data);
            self->source = 0;
            auto callback = std::move(self->callback);
            if (callback) callback();
            return G_SOURCE_REMOVE;
        }, this);
    }
private:
    guint source = 0;
    std::function<void()> callback;
};
}
