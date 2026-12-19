#pragma once
#include <gtk/gtk.h>
#include <string>
#include <utility>
#include <vector>
#include "filesystem.h"
#include "control/settings/PageTemplateSettings.h"
#include "util/Color.h"
#include "model/BackgroundImage.h"
class MainWindow;

/** Page actions remain native; reusable photographic backgrounds are user assets. */
class PageSettingsPanel {
public:
    explicit PageSettingsPanel(MainWindow* window);
    ~PageSettingsPanel();
    void show();
    void qaCommand(const std::string& operation);
private:
    MainWindow* window;
    GtkWidget *dialog=nullptr,*chooser=nullptr,*gallery=nullptr,*status=nullptr,*apply=nullptr,*importButton=nullptr,*name=nullptr,*remove=nullptr,*confirmation=nullptr;
    fs::path directory,selected;
    bool importing=false;
    std::vector<std::pair<GtkWidget*,std::string>> actions;
    std::vector<GObject*> observed;
    struct SizeControls{GtkWidget *preset,*width,*height,*unit,*portrait,*landscape,*preview,*summary,*body,*commit,*accept,*note;};
    struct ColorControls{GtkWidget *style,*color,*preview,*paint,*future;};
    struct DefaultsControls{GtkWidget *summary,*copySize,*copyBackground;};
    struct Preset{std::string name;double width,height;};
    std::vector<SizeControls> sizes;
    std::vector<ColorControls> colors;
    std::vector<DefaultsControls> defaults;
    std::vector<Preset> presets;
    std::vector<PageType> pageTypes;
    GtkWidget *stack=nullptr,*sectionTitle=nullptr,*sectionDescription=nullptr;
    bool syncing=false,forFuture=false;
    int unitIndex=0;
    double draftWidth=595.2756,draftHeight=841.8898;
    Color draftColor{0xffffffff};
    PageType draftBackground;
    PageTemplateSettings templateModel;
    BackgroundImage draftImage;
    GtkWidget *fullPreview=nullptr,*modelChoice=nullptr;
    std::vector<fs::path> modelPaths;
    GtkWidget* previewCard();
    void selectModel(const fs::path& path);
    GtkWidget* sizeCard();
    GtkWidget* colorCard();
    GtkWidget* defaultsCard();
    GtkWidget* quickCard();
    GtkWidget* importCard();
    GtkWidget* nativeMenu();
    GtkWidget* buildUserContent();
    void readPage();
    void syncControls();
    void saveDefaults();
    void applySize(bool close=false);
    void applyColor();
    void applyBackground();
    void preview(cairo_t* cr,GtkWidget* widget,bool color);
    void build();
    void reload();
    void chooseImage();
    void applySelected();
    void deleteSelected();
    void actionButton(GtkWidget* box,const char* label,const char* action);
    void error(const std::string& message);
    void writeQaState();
};
