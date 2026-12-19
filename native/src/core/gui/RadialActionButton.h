#pragma once
#include <gtk/gtk.h>

namespace xoj::radial {
// Action synchronization must update appearance without emitting clicked.
// GtkToggleButton emits clicked from set_active, including during action binding.
inline void syncActionButton(GObject* action, GParamSpec*, gpointer data) {
    auto* button = GTK_WIDGET(data);
    auto* state = g_action_get_state(G_ACTION(action));
    if (!state) return;
    auto* target = gtk_actionable_get_action_target_value(GTK_ACTIONABLE(button));
    bool selected = target ? g_variant_equal(state, target) :
        g_variant_is_of_type(state, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(state);
    g_variant_unref(state);
    if (selected) gtk_widget_set_state_flags(button, GTK_STATE_FLAG_CHECKED, false);
    else gtk_widget_unset_state_flags(button, GTK_STATE_FLAG_CHECKED);
}

inline GtkWidget* actionButton(const char* label, const char* name, GAction* action, GVariant* target) {
    auto* button = gtk_button_new_with_label(label);
    if (target) gtk_actionable_set_action_target_value(GTK_ACTIONABLE(button), target);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(button), name);
    g_signal_connect_object(action, "notify::state", G_CALLBACK(syncActionButton), button, GConnectFlags(0));
    syncActionButton(G_OBJECT(action), nullptr, button);
    return button;
}
}
