#pragma once
#include <memory>
#include <string>
#include <gtk/gtk.h>
#include "filesystem.h"
class Control;

class MathConversionController: public std::enable_shared_from_this<MathConversionController> {
public:
    explicit MathConversionController(Control* control): control(control) {}
    ~MathConversionController();
    bool setEnabled(bool enabled);
    void selectionFinished();
    void reset();
    void historyChanged();
    void toolChanged();
    void installStatus(GtkOverlay* overlay);
    void qaCommand(const std::string& operation);
private:
    struct Job;
    Control* control;
    bool armed = false, applying = false;
    uint64_t revision = 0;
    guint polling = 0;
    fs::path activeFolder;
    GtkWidget *status = nullptr, *message = nullptr;
    guint hideTimer = 0;
    void notice(const char* text, bool persistent = false);
    void convertSelection();
    void accept(const Job& job);
};
