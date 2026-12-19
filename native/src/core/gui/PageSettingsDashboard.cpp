#include "PageSettingsPanel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>
#include "MainWindow.h"
#include "PaperFormatUtils.h"
#include "control/Control.h"
#include "control/PageBackgroundChangeController.h"
#include "control/pagetype/PageTypeHandler.h"
#include "control/settings/Settings.h"
#include "gui/toolbarMenubar/ToolMenuHandler.h"
#include "model/Document.h"
#include "model/FormatDefinitions.h"
#include "model/PaperSize.h"
#include "model/XojPage.h"
#include "view/background/BackgroundView.h"
#include "view/background/ImageBackgroundView.h"
#include "pdf/base/XojPdfPage.h"

namespace {
void style(GtkWidget* widget,const char* value){gtk_style_context_add_class(gtk_widget_get_style_context(widget),value);}
GtkWidget* label(const char* text,const char* css=nullptr){auto* widget=gtk_label_new(text);gtk_label_set_xalign(GTK_LABEL(widget),0);gtk_label_set_line_wrap(GTK_LABEL(widget),true);if(css)style(widget,css);return widget;}
GtkWidget* card(const char* title,const char* icon){
    auto* box=gtk_box_new(GTK_ORIENTATION_VERTICAL,12);style(box,"ps-card");gtk_widget_set_hexpand(box,true);gtk_widget_set_valign(box,GTK_ALIGN_START);
    auto* heading=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);gtk_box_pack_start(GTK_BOX(heading),gtk_image_new_from_icon_name(icon,GTK_ICON_SIZE_LARGE_TOOLBAR),false,false,0);gtk_box_pack_start(GTK_BOX(heading),label(title,"ps-card-title"),true,true,0);gtk_box_pack_start(GTK_BOX(box),heading,false,false,0);return box;
}
GtkWidget* button(const char* text){auto* result=gtk_button_new_with_label(text);gtk_widget_set_halign(result,GTK_ALIGN_START);return result;}
void row(GtkWidget* grid,int index,const char* caption,GtkWidget* value){auto* text=label(caption);gtk_widget_set_valign(text,GTK_ALIGN_CENTER);gtk_grid_attach(GTK_GRID(grid),text,0,index,1,1);gtk_grid_attach(GTK_GRID(grid),value,1,index,1,1);gtk_widget_set_hexpand(value,true);}
std::string dimensions(double width,double height,int unit){std::ostringstream out;out<<std::fixed<<std::setprecision(2)<<width/XOJ_UNITS[unit].scale<<" × "<<height/XOJ_UNITS[unit].scale<<" "<<XOJ_UNITS[unit].name;return out.str();}
void installStyle(GdkScreen* screen){
    if(g_object_get_data(G_OBJECT(screen),"archey-page-dashboard-css"))return;
    auto* provider=gtk_css_provider_new();gtk_css_provider_load_from_data(provider,R"CSS(
    .page-settings-window {background-color:@theme_bg_color;font-family:"Segoe UI",sans-serif;font-size:14px;color:@theme_fg_color;}
    .page-settings-window headerbar {padding:8px 16px;border-bottom:1px solid alpha(@theme_fg_color,.10);box-shadow:none;}
    .page-settings-window .ps-nav {background-color:alpha(@theme_fg_color,.025);border-right:1px solid alpha(@theme_fg_color,.10);padding:20px 10px;}
    .page-settings-window .ps-nav row {padding:12px 14px;margin:4px 0;border-radius:10px;min-height:28px;}
    .page-settings-window .ps-nav row:selected {background-image:none;background-color:alpha(#f5262b,.16);color:#d92128;}
    .page-settings-window .ps-nav row:hover {background-color:alpha(#f5262b,.08);}
    .page-settings-window .ps-section-title {font-size:25px;font-weight:700;}
    .page-settings-window .ps-subtitle {opacity:.7;font-size:13px;}
    .page-settings-window .ps-card {padding:18px;border:1px solid alpha(@theme_fg_color,.13);border-radius:12px;background-color:alpha(@theme_base_color,.66);box-shadow:0 2px 5px alpha(black,.025);}
    .page-settings-window .ps-card-title {font-size:16px;font-weight:700;}
    .page-settings-window .ps-cards {padding:1px;}
    .page-settings-window button {border-radius:7px;box-shadow:none;min-height:27px;padding:5px 10px;}
    .page-settings-window entry,.page-settings-window spinbutton,.page-settings-window combobox button {border-radius:7px;min-height:29px;}
    .page-settings-window .ps-primary {background-image:linear-gradient(#f34b50,#d51f27);color:white;border-color:#d51f27;}
    .page-settings-window .ps-orientation:checked {background-image:none;background-color:alpha(#f5262b,.16);border-color:#f5262b;}
    .page-settings-window .ps-preview {background-color:alpha(@theme_fg_color,.035);border-radius:9px;}
    .page-settings-window .ps-swatch {padding:3px;min-width:26px;min-height:23px;border:1px solid alpha(@theme_fg_color,.2);}
    .page-settings-window .ps-import {padding:22px;border:1px dashed alpha(#f5262b,.55);border-radius:12px;background-color:alpha(#f5262b,.025);}
    .page-settings-window flowboxchild {border-radius:9px;}
    .page-settings-window flowboxchild:selected {background-color:alpha(#f5262b,.18);}
    .page-settings-window check:checked {background-image:none;background-color:#f5262b;border-color:#f5262b;}
    )CSS",-1,nullptr);
    gtk_style_context_add_provider_for_screen(screen,GTK_STYLE_PROVIDER(provider),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION+5);g_object_unref(provider);g_object_set_data(G_OBJECT(screen),"archey-page-dashboard-css",GINT_TO_POINTER(1));
}
}

void PageSettingsPanel::preview(cairo_t* cr,GtkWidget* widget,bool){
    double width=gtk_widget_get_allocated_width(widget),height=gtk_widget_get_allocated_height(widget);
    double scale=std::max(.001,std::min((width-28)/draftWidth,(height-26)/draftHeight));
    double w=draftWidth*scale,h=draftHeight*scale,x=(width-w)/2,y=(height-h)/2;
    cairo_set_source_rgba(cr,0,0,0,.12);cairo_rectangle(cr,x+3,y+4,w,h);cairo_fill(cr);
    cairo_save(cr);cairo_translate(cr,x,y);cairo_scale(cr,scale,scale);
    cairo_rectangle(cr,0,0,draftWidth,draftHeight);cairo_clip(cr);
    auto rgba=Util::rgb_to_GdkRGBA(draftColor);gdk_cairo_set_source_rgba(cr,&rgba);cairo_paint(cr);
    if(draftBackground.isImagePage()) {
        xoj::view::ImageBackgroundView(draftWidth,draftHeight,draftImage).draw(cr);
    } else if(draftBackground.isPdfPage()) {
        auto page=window->getControl()->getCurrentPage();
        if(page)if(auto pdf=window->getControl()->getDocument()->getPdfPage(page->getPdfPageNr()))pdf->render(cr);
    } else if(auto view=xoj::view::BackgroundView::createRuled(draftWidth,draftHeight,draftColor,draftBackground,1.5))view->draw(cr);
    cairo_restore(cr);cairo_rectangle(cr,x,y,w,h);cairo_set_source_rgba(cr,.2,.2,.2,.35);cairo_set_line_width(cr,1);cairo_stroke(cr);
}
GtkWidget* PageSettingsPanel::previewCard(){
    auto* box=card("Pré-visualização da página","document-page-setup-symbolic");
    modelChoice=gtk_combo_box_text_new();gtk_box_pack_start(GTK_BOX(box),modelChoice,false,false,0);
    g_signal_connect(modelChoice,"changed",G_CALLBACK((+[](GtkComboBox* combo,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;int index=gtk_combo_box_get_active(combo);if(index>0&&size_t(index)<=self->modelPaths.size())self->selectModel(self->modelPaths[index-1]);})),this);
    fullPreview=gtk_drawing_area_new();style(fullPreview,"ps-preview");gtk_widget_set_size_request(fullPreview,240,350);gtk_widget_set_hexpand(fullPreview,true);
    g_signal_connect(fullPreview,"draw",G_CALLBACK((+[](GtkWidget* widget,cairo_t* cr,gpointer self)->gboolean{static_cast<PageSettingsPanel*>(self)->preview(cr,widget,true);return true;})),this);
    gtk_box_pack_start(GTK_BOX(box),fullPreview,true,true,0);
    gtk_box_pack_start(GTK_BOX(box),label("Prévia do fundo, sem alterar as anotações.","ps-subtitle"),false,false,0);
    auto* commit=button("Aplicar configuração da página");style(commit,"ps-primary");gtk_box_pack_start(GTK_BOX(box),commit,false,false,0);
    g_signal_connect(commit,"clicked",G_CALLBACK((+[](GtkButton*,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);auto color=self->draftColor;self->applySize();self->applyBackground();self->draftColor=color;self->applyColor();self->syncControls();})),this);
    return box;
}
GtkWidget* PageSettingsPanel::sizeCard(){
    auto* box=card("Formato, tamanho e orientação","document-page-setup-symbolic");
    auto* body=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,14);auto* grid=gtk_grid_new();gtk_grid_set_row_spacing(GTK_GRID(grid),12);gtk_grid_set_column_spacing(GTK_GRID(grid),12);
    SizeControls controls{};controls.body=body;controls.preset=gtk_combo_box_text_new();
    for(auto& preset:presets){gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(controls.preset),preset.name.c_str());}
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(controls.preset),"Personalizado");row(grid,0,"Modelo",controls.preset);
    controls.width=gtk_spin_button_new_with_range(.01,20000,.1);controls.height=gtk_spin_button_new_with_range(.01,20000,.1);gtk_spin_button_set_digits(GTK_SPIN_BUTTON(controls.width),2);gtk_spin_button_set_digits(GTK_SPIN_BUTTON(controls.height),2);gtk_entry_set_width_chars(GTK_ENTRY(controls.width),7);gtk_entry_set_width_chars(GTK_ENTRY(controls.height),7);
    row(grid,1,"Largura",controls.width);row(grid,2,"Altura",controls.height);
    controls.unit=gtk_combo_box_text_new();for(int i=0;i<XOJ_UNIT_COUNT;++i)gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(controls.unit),XOJ_UNITS[i].name);row(grid,3,"Unidade",controls.unit);
    auto* orientation=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);controls.portrait=gtk_toggle_button_new_with_label("Retrato");controls.landscape=gtk_toggle_button_new_with_label("Paisagem");style(controls.portrait,"ps-orientation");style(controls.landscape,"ps-orientation");gtk_box_pack_start(GTK_BOX(orientation),controls.portrait,true,true,0);gtk_box_pack_start(GTK_BOX(orientation),controls.landscape,true,true,0);row(grid,4,"Orientação",orientation);
    auto* paper=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);style(paper,"ps-preview");controls.preview=gtk_drawing_area_new();gtk_widget_set_size_request(controls.preview,116,160);controls.summary=gtk_label_new("");gtk_label_set_line_wrap(GTK_LABEL(controls.summary),true);style(controls.summary,"ps-subtitle");gtk_box_pack_start(GTK_BOX(paper),controls.preview,false,false,0);gtk_box_pack_start(GTK_BOX(paper),controls.summary,false,false,8);
    gtk_box_pack_start(GTK_BOX(body),grid,true,true,0);gtk_box_pack_start(GTK_BOX(body),paper,false,false,0);gtk_box_pack_start(GTK_BOX(box),body,true,true,0);
    auto* actions=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);auto* reset=button("Redefinir");auto* commit=button("Aplicar");auto* ok=button("OK");style(ok,"ps-primary");gtk_box_pack_start(GTK_BOX(actions),reset,false,false,0);gtk_box_pack_end(GTK_BOX(actions),ok,false,false,0);gtk_box_pack_end(GTK_BOX(actions),commit,false,false,0);gtk_box_pack_start(GTK_BOX(box),actions,false,false,0);
    g_signal_connect(reset,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){auto* panel=static_cast<PageSettingsPanel*>(self);auto page=panel->window->getControl()->getCurrentPage();if(page){panel->draftWidth=page->getWidth();panel->draftHeight=page->getHeight();panel->syncControls();}})),this);
    g_signal_connect(commit,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){static_cast<PageSettingsPanel*>(self)->applySize();})),this);
    g_signal_connect(ok,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){static_cast<PageSettingsPanel*>(self)->applySize(true);})),this);
    g_signal_connect(controls.preview,"draw",G_CALLBACK((+[](GtkWidget* widget,cairo_t* cr,gpointer self)->gboolean{static_cast<PageSettingsPanel*>(self)->preview(cr,widget,false);return true;})),this);
    for(auto* spin:{controls.width,controls.height})g_signal_connect(spin,"value-changed",G_CALLBACK((+[](GtkSpinButton* spin,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;for(auto& group:self->sizes){if(group.width==GTK_WIDGET(spin))self->draftWidth=gtk_spin_button_get_value(spin)*XOJ_UNITS[self->unitIndex].scale;if(group.height==GTK_WIDGET(spin))self->draftHeight=gtk_spin_button_get_value(spin)*XOJ_UNITS[self->unitIndex].scale;}self->syncControls();})),this);
    g_signal_connect(controls.unit,"changed",G_CALLBACK((+[](GtkComboBox* box,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;self->unitIndex=std::clamp(gtk_combo_box_get_active(box),0,XOJ_UNIT_COUNT-1);self->syncControls();})),this);
    g_signal_connect(controls.preset,"changed",G_CALLBACK((+[](GtkComboBox* box,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;int index=gtk_combo_box_get_active(box);if(index<0||size_t(index)>=self->presets.size())return;bool landscape=self->draftWidth>self->draftHeight;self->draftWidth=std::min(self->presets[index].width,self->presets[index].height);self->draftHeight=std::max(self->presets[index].width,self->presets[index].height);if(landscape)std::swap(self->draftWidth,self->draftHeight);self->syncControls();})),this);
    for(auto* orientationButton:{controls.portrait,controls.landscape})g_signal_connect(orientationButton,"clicked",G_CALLBACK((+[](GtkButton* button,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;for(auto& group:self->sizes){bool landscape=GTK_WIDGET(button)==group.landscape;if(GTK_WIDGET(button)!=group.landscape&&GTK_WIDGET(button)!=group.portrait)continue;double small=std::min(self->draftWidth,self->draftHeight),large=std::max(self->draftWidth,self->draftHeight);self->draftWidth=landscape?large:small;self->draftHeight=landscape?small:large;}self->syncControls();})),this);
    // Apply buttons share the native PDF-format restriction as the fields.
    controls.commit=commit;controls.accept=ok;controls.note=label("O formato desta página é definido pelo PDF.","ps-subtitle");gtk_box_pack_start(GTK_BOX(box),controls.note,false,false,0);
    sizes.push_back(controls);return box;
}

GtkWidget* PageSettingsPanel::colorCard(){
    auto* box=card("Fundo e cor do papel","applications-graphics-symbolic");ColorControls controls{};
    auto* type=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);controls.style=gtk_combo_box_text_new();
    for(auto& info:window->getControl()->getPageTypes()->getPageTypes())gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(controls.style),info->name.c_str());
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(controls.style),"Manter fundo atual");auto* change=button("Aplicar fundo");gtk_box_pack_start(GTK_BOX(type),controls.style,true,true,0);gtk_box_pack_start(GTK_BOX(type),change,false,false,0);gtk_box_pack_start(GTK_BOX(box),type,false,false,0);
    g_signal_connect(controls.style,"changed",G_CALLBACK((+[](GtkComboBox* box,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;int index=gtk_combo_box_get_active(box);if(index>=0&&size_t(index)<self->pageTypes.size())self->draftBackground=self->pageTypes[index];self->syncControls();})),this);
    g_signal_connect(change,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){static_cast<PageSettingsPanel*>(self)->applyBackground();})),this);
    auto* body=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,14);controls.paint=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);auto* swatches=gtk_grid_new();gtk_grid_set_row_spacing(GTK_GRID(swatches),7);gtk_grid_set_column_spacing(GTK_GRID(swatches),7);
    const std::array<uint32_t,12> palette={0xffffd8d6,0xffffedc9,0xfffffac5,0xffe4f4d1,0xffd8e8fc,0xffeee0f0,0xfffaf7f1,0xffe5e5e5,0xffffffff,0xffc9effc,0xffcbf5e7,0xffffd6e6};
    for(size_t i=0;i<palette.size();++i){auto* swatch=gtk_button_new();style(swatch,"ps-swatch");auto* image=gtk_drawing_area_new();gtk_widget_set_size_request(image,29,20);g_object_set_data(G_OBJECT(image),"color",GUINT_TO_POINTER(palette[i]));gtk_container_add(GTK_CONTAINER(swatch),image);
        auto* tooltip=g_strdup_printf("#%06X",palette[i]&0xffffff);gtk_widget_set_tooltip_text(swatch,tooltip);g_free(tooltip);g_object_set_data(G_OBJECT(swatch),"color",GUINT_TO_POINTER(palette[i]));
        g_signal_connect(image,"draw",G_CALLBACK((+[](GtkWidget* image,cairo_t* cr,gpointer)->gboolean{auto color=Util::rgb_to_GdkRGBA(Color(GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(image),"color"))));gdk_cairo_set_source_rgba(cr,&color);cairo_paint(cr);return true;})),nullptr);
        g_signal_connect(swatch,"clicked",G_CALLBACK((+[](GtkButton* button,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);self->draftColor=Color(GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button),"color")));self->syncControls();})),this);gtk_grid_attach(GTK_GRID(swatches),swatch,int(i%6),int(i/6),1,1);
    }
    gtk_box_pack_start(GTK_BOX(controls.paint),swatches,false,false,0);auto* custom=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);controls.color=gtk_color_button_new();gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(controls.color),false);gtk_box_pack_start(GTK_BOX(custom),label("Personalizada"),false,false,0);gtk_box_pack_start(GTK_BOX(custom),controls.color,true,true,0);gtk_box_pack_start(GTK_BOX(controls.paint),custom,false,false,0);
    controls.future=gtk_check_button_new_with_label("Aplicar a cor às novas páginas");gtk_box_pack_start(GTK_BOX(controls.paint),controls.future,false,false,0);auto* commit=button("Aplicar cor");style(commit,"ps-primary");gtk_box_pack_start(GTK_BOX(controls.paint),commit,false,false,0);
    controls.preview=gtk_drawing_area_new();style(controls.preview,"ps-preview");gtk_widget_set_size_request(controls.preview,112,184);gtk_widget_set_valign(controls.preview,GTK_ALIGN_CENTER);gtk_box_pack_start(GTK_BOX(body),controls.paint,true,true,0);gtk_box_pack_start(GTK_BOX(body),controls.preview,false,false,0);gtk_box_pack_start(GTK_BOX(box),body,true,true,0);
    g_signal_connect(controls.preview,"draw",G_CALLBACK((+[](GtkWidget* widget,cairo_t* cr,gpointer self)->gboolean{static_cast<PageSettingsPanel*>(self)->preview(cr,widget,true);return true;})),this);
    g_signal_connect(controls.color,"color-set",G_CALLBACK((+[](GtkColorButton* button,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);GdkRGBA rgba;gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(button),&rgba);self->draftColor=Util::GdkRGBA_to_argb(rgba);self->syncControls();})),this);
    g_signal_connect(controls.future,"toggled",G_CALLBACK((+[](GtkToggleButton* button,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;self->forFuture=gtk_toggle_button_get_active(button);self->syncControls();})),this);
    g_signal_connect(commit,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){static_cast<PageSettingsPanel*>(self)->applyColor();})),this);colors.push_back(controls);return box;
}

GtkWidget* PageSettingsPanel::defaultsCard(){
    auto* box=card("Modelo e tamanho das novas páginas","document-new-symbolic");DefaultsControls controls{};controls.summary=label("");controls.copySize=gtk_check_button_new_with_label("Copiar tamanho da página atual");controls.copyBackground=gtk_check_button_new_with_label("Copiar fundo da página atual");
    gtk_box_pack_start(GTK_BOX(box),controls.summary,false,false,0);gtk_box_pack_start(GTK_BOX(box),controls.copySize,false,false,0);gtk_box_pack_start(GTK_BOX(box),controls.copyBackground,false,false,0);
    for(auto* check:{controls.copySize,controls.copyBackground})g_signal_connect(check,"toggled",G_CALLBACK((+[](GtkToggleButton* button,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);if(self->syncing)return;for(auto& group:self->defaults){if(group.copySize==GTK_WIDGET(button))self->templateModel.setCopyLastPageSize(gtk_toggle_button_get_active(button));if(group.copyBackground==GTK_WIDGET(button))self->templateModel.setCopyLastPageSettings(gtk_toggle_button_get_active(button));}self->saveDefaults();self->syncControls();})),this);
    auto* useSize=button("Usar tamanho escolhido como padrão");gtk_box_pack_start(GTK_BOX(box),useSize,false,false,0);g_signal_connect(useSize,"clicked",G_CALLBACK((+[](GtkButton*,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);self->templateModel.setPageWidth(self->draftWidth);self->templateModel.setPageHeight(self->draftHeight);self->templateModel.setCopyLastPageSize(false);self->saveDefaults();self->syncControls();})),this);
    actionButton(box,"Opções avançadas de novas páginas…","configure-page-template");defaults.push_back(controls);return box;
}
GtkWidget* PageSettingsPanel::quickCard(){
    auto* box=card("Ações rápidas de página","view-list-symbolic");
    actionButton(box,"Nova página antes","new-page-before");actionButton(box,"Nova página após","new-page-after");actionButton(box,"Duplicar página","duplicate-page");actionButton(box,"Excluir página","delete-page");return box;
}
GtkWidget* PageSettingsPanel::importCard(){
    auto* box=card("Modelos do usuário","avatar-default-symbolic");auto* drop=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,18);style(drop,"ps-import");auto* icon=gtk_image_new_from_icon_name("image-x-generic-symbolic",GTK_ICON_SIZE_DIALOG);gtk_box_pack_start(GTK_BOX(drop),icon,false,false,8);auto* info=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);gtk_box_pack_start(GTK_BOX(info),label("Importe um modelo de página","ps-card-title"),false,false,0);gtk_box_pack_start(GTK_BOX(info),label("Imagem como fundo · até 32 MB e 32 megapixels","ps-subtitle"),false,false,0);auto* open=button("Importar imagem…");style(open,"ps-primary");gtk_box_pack_start(GTK_BOX(info),open,false,false,0);gtk_box_pack_start(GTK_BOX(drop),info,true,true,0);gtk_box_pack_start(GTK_BOX(box),drop,false,false,0);
    g_signal_connect(open,"clicked",G_CALLBACK((+[](GtkButton*,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);gtk_stack_set_visible_child_name(GTK_STACK(self->stack),"user");self->chooseImage();})),this);return box;
}

void PageSettingsPanel::build(){
    dialog=gtk_dialog_new_with_buttons("Configurações de Página",GTK_WINDOW(window->getWindow()),GTK_DIALOG_MODAL,"Fechar",GTK_RESPONSE_CLOSE,nullptr);style(dialog,"page-settings-window");installStyle(gtk_widget_get_screen(dialog));g_object_set_data(G_OBJECT(dialog),"page-settings-owner",this);
    auto* monitor=gdk_display_get_monitor_at_window(gtk_widget_get_display(window->getWindow()),gtk_widget_get_window(window->getWindow()));GdkRectangle available{0,0,1200,850};if(monitor)gdk_monitor_get_workarea(monitor,&available);gtk_window_set_default_size(GTK_WINDOW(dialog),std::min(1160,available.width-40),std::min(820,available.height-60));
    auto* header=gtk_header_bar_new();gtk_header_bar_set_title(GTK_HEADER_BAR(header),"Configurações de Página");gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header),true);gtk_header_bar_pack_start(GTK_HEADER_BAR(header),gtk_image_new_from_icon_name("document-page-setup-symbolic",GTK_ICON_SIZE_LARGE_TOOLBAR));gtk_widget_show_all(header);gtk_window_set_titlebar(GTK_WINDOW(dialog),header);
    g_signal_connect(dialog,"response",G_CALLBACK((+[](GtkDialog* dialog,gint,gpointer){gtk_widget_hide(GTK_WIDGET(dialog));})),nullptr);g_signal_connect(dialog,"delete-event",G_CALLBACK((+[](GtkWidget* widget,GdkEvent*,gpointer)->gboolean{gtk_widget_hide(widget);return true;})),nullptr);gtk_widget_insert_action_group(dialog,"win",G_ACTION_GROUP(window->getWindow()));
    PaperFormatUtils::PaperFormatMenuOptionVector paperSizes;PaperFormatUtils::loadDefaultPaperSizes(paperSizes);for(auto& value:paperSizes)if(value.index()){auto& paper=std::get<xoj::util::GtkPaperSizeUPtr>(value);presets.push_back({gtk_paper_size_get_display_name(paper.get()),gtk_paper_size_get_width(paper.get(),GTK_UNIT_POINTS),gtk_paper_size_get_height(paper.get(),GTK_UNIT_POINTS)});}
    for(auto& info:window->getControl()->getPageTypes()->getPageTypes())pageTypes.push_back(info->page);
    auto* content=gtk_dialog_get_content_area(GTK_DIALOG(dialog));auto* body=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0);gtk_box_pack_start(GTK_BOX(content),body,true,true,0);
    auto* navigation=gtk_list_box_new();style(navigation,"ps-nav");gtk_widget_set_size_request(navigation,164,-1);gtk_widget_set_valign(navigation,GTK_ALIGN_FILL);gtk_box_pack_start(GTK_BOX(body),navigation,false,false,0);
    auto* right=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);gtk_box_pack_start(GTK_BOX(body),right,true,true,0);auto* heading=gtk_box_new(GTK_ORIENTATION_VERTICAL,3);gtk_widget_set_margin_start(heading,24);gtk_widget_set_margin_top(heading,18);gtk_widget_set_margin_bottom(heading,8);sectionTitle=label("Página","ps-section-title");sectionDescription=label("Formato, fundo e padrões das páginas do documento.","ps-subtitle");gtk_box_pack_start(GTK_BOX(heading),sectionTitle,false,false,0);gtk_box_pack_start(GTK_BOX(heading),sectionDescription,false,false,0);gtk_box_pack_start(GTK_BOX(right),heading,false,false,0);
    stack=gtk_stack_new();g_object_set_data(G_OBJECT(stack),"settings-navigation",navigation);gtk_stack_set_transition_type(GTK_STACK(stack),GTK_STACK_TRANSITION_TYPE_CROSSFADE);gtk_stack_set_transition_duration(GTK_STACK(stack),130);gtk_box_pack_start(GTK_BOX(right),stack,true,true,0);
    const char* ids[]={"general","page","background","models","user"};const char* titles[]={"Geral","Página","Fundo","Modelos","Usuário"};const char* icons[]={"preferences-system-symbolic","document-page-setup-symbolic","applications-graphics-symbolic","view-grid-symbolic","avatar-default-symbolic"};
    for(int i=0;i<5;++i){auto* item=gtk_list_box_row_new();auto* rowBox=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,12);gtk_box_pack_start(GTK_BOX(rowBox),gtk_image_new_from_icon_name(icons[i],GTK_ICON_SIZE_LARGE_TOOLBAR),false,false,0);gtk_box_pack_start(GTK_BOX(rowBox),label(titles[i]),true,true,0);gtk_container_add(GTK_CONTAINER(item),rowBox);g_object_set_data_full(G_OBJECT(item),"section",g_strdup(ids[i]),g_free);gtk_list_box_insert(GTK_LIST_BOX(navigation),item,-1);
        auto* scroll=gtk_scrolled_window_new(nullptr,nullptr);gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);auto* page=gtk_box_new(GTK_ORIENTATION_VERTICAL,16);gtk_container_set_border_width(GTK_CONTAINER(page),20);gtk_container_add(GTK_CONTAINER(scroll),page);gtk_stack_add_titled(GTK_STACK(stack),scroll,ids[i],titles[i]);
        if(i==1){auto* layout=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,16);auto* preview=previewCard();gtk_widget_set_size_request(preview,270,-1);auto* grid=gtk_grid_new();style(grid,"ps-cards");gtk_grid_set_row_spacing(GTK_GRID(grid),16);gtk_grid_attach(GTK_GRID(grid),sizeCard(),0,0,1,1);gtk_grid_attach(GTK_GRID(grid),colorCard(),0,1,1,1);gtk_grid_attach(GTK_GRID(grid),defaultsCard(),0,2,1,1);gtk_grid_attach(GTK_GRID(grid),quickCard(),0,3,1,1);gtk_grid_attach(GTK_GRID(grid),importCard(),0,4,1,1);auto* controlsScroll=gtk_scrolled_window_new(nullptr,nullptr);gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(controlsScroll),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);gtk_widget_set_size_request(controlsScroll,440,490);gtk_widget_set_vexpand(controlsScroll,true);gtk_container_add(GTK_CONTAINER(controlsScroll),grid);gtk_box_pack_start(GTK_BOX(layout),controlsScroll,true,true,0);gtk_box_pack_start(GTK_BOX(layout),preview,false,false,0);gtk_box_pack_start(GTK_BOX(page),layout,true,true,0);}
        else if(i==0){gtk_box_pack_start(GTK_BOX(page),defaultsCard(),false,false,0);auto* native=card("Opções do Xournal++","preferences-system-symbolic");gtk_box_pack_start(GTK_BOX(native),nativeMenu(),false,false,0);gtk_box_pack_start(GTK_BOX(native),label("Os padrões de novas páginas são salvos no perfil do usuário.","ps-subtitle"),false,false,0);gtk_box_pack_start(GTK_BOX(page),native,false,false,0);}
        else if(i==2){gtk_box_pack_start(GTK_BOX(page),colorCard(),false,false,0);auto* native=card("Configurações avançadas de fundo","applications-graphics-symbolic");gtk_box_pack_start(GTK_BOX(native),nativeMenu(),false,false,0);gtk_box_pack_start(GTK_BOX(page),native,false,false,0);}
        else if(i==3){gtk_box_pack_start(GTK_BOX(page),defaultsCard(),false,false,0);gtk_box_pack_start(GTK_BOX(page),importCard(),false,false,0);}
        else gtk_box_pack_start(GTK_BOX(page),buildUserContent(),true,true,0);
    }
    g_signal_connect(navigation,"row-selected",G_CALLBACK((+[](GtkListBox*,GtkListBoxRow* row,gpointer data){if(!row)return;auto* self=static_cast<PageSettingsPanel*>(data);auto* section=static_cast<const char*>(g_object_get_data(G_OBJECT(row),"section"));gtk_stack_set_visible_child_name(GTK_STACK(self->stack),section);})),this);
    g_signal_connect(stack,"notify::visible-child-name",G_CALLBACK((+[](GObject*,GParamSpec*,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);const char* section=gtk_stack_get_visible_child_name(GTK_STACK(self->stack));const char* title="Página";const char* description="Formato, fundo e padrões das páginas do documento.";if(g_strcmp0(section,"general")==0){title="Geral";description="Padrões de novas páginas e opções do editor.";}else if(g_strcmp0(section,"background")==0){title="Fundo";description="Estilo e cor do papel da página atual.";}else if(g_strcmp0(section,"models")==0){title="Modelos";description="Configure novas páginas ou importe um fundo personalizado.";}else if(g_strcmp0(section,"user")==0){title="Modelos do usuário";description="Seus modelos importados, salvos com miniaturas.";}gtk_label_set_text(GTK_LABEL(self->sectionTitle),title);gtk_label_set_text(GTK_LABEL(self->sectionDescription),description);auto* navigation=GTK_WIDGET(g_object_get_data(G_OBJECT(self->stack),"settings-navigation"));auto* rows=gtk_container_get_children(GTK_CONTAINER(navigation));for(auto* item=rows;item;item=item->next){auto* id=static_cast<const char*>(g_object_get_data(G_OBJECT(item->data),"section"));if(g_strcmp0(id,section)==0){gtk_list_box_select_row(GTK_LIST_BOX(navigation),GTK_LIST_BOX_ROW(item->data));break;}}g_list_free(rows);})),this);
    gtk_widget_set_margin_start(status,20);gtk_widget_set_margin_end(status,20);gtk_widget_set_margin_bottom(status,8);style(status,"ps-subtitle");gtk_box_pack_start(GTK_BOX(content),status,false,false,0);gtk_list_box_select_row(GTK_LIST_BOX(navigation),gtk_list_box_get_row_at_index(GTK_LIST_BOX(navigation),1));gtk_widget_show_all(content);gtk_stack_set_visible_child_name(GTK_STACK(stack),"page");
}

void PageSettingsPanel::readPage(){
    auto* control=window->getControl();auto page=control->getCurrentPage();if(!page)return;draftWidth=page->getWidth();draftHeight=page->getHeight();draftColor=page->getBackgroundColor();draftBackground=page->getBackgroundType();draftImage=page->getBackgroundImage();templateModel=control->getSettings()->getPageTemplateSettings();unitIndex=std::clamp(control->getSettings()->getSizeUnitIndex(),0,XOJ_UNIT_COUNT-1);forFuture=!templateModel.isCopyLastPageSettings()&&templateModel.getBackgroundColor()==draftColor&&templateModel.getBackgroundType()==draftBackground;syncControls();
}
void PageSettingsPanel::syncControls(){
    syncing=true;if(modelChoice){int index=0;if(draftBackground.isImagePage())for(size_t i=0;i<modelPaths.size();++i)if(modelPaths[i]==selected)index=int(i+1);gtk_combo_box_set_active(GTK_COMBO_BOX(modelChoice),index);}if(fullPreview)gtk_widget_queue_draw(fullPreview);auto page=window->getControl()->getCurrentPage();bool formatEnabled=page&&!page->getBackgroundType().isPdfPage();bool colorEnabled=page&&!draftBackground.isSpecial();
    int presetIndex=int(presets.size());for(size_t i=0;i<presets.size();++i){double w=std::min(presets[i].width,presets[i].height),h=std::max(presets[i].width,presets[i].height);if(draftWidth>draftHeight)std::swap(w,h);if(std::abs(w-draftWidth)<.5&&std::abs(h-draftHeight)<.5){presetIndex=int(i);break;}}
    for(auto& group:sizes){gtk_widget_set_sensitive(group.body,formatEnabled);gtk_widget_set_sensitive(group.commit,formatEnabled);gtk_widget_set_sensitive(group.accept,formatEnabled);gtk_widget_set_visible(group.note,!formatEnabled);gtk_combo_box_set_active(GTK_COMBO_BOX(group.preset),presetIndex);gtk_combo_box_set_active(GTK_COMBO_BOX(group.unit),unitIndex);gtk_spin_button_set_value(GTK_SPIN_BUTTON(group.width),draftWidth/XOJ_UNITS[unitIndex].scale);gtk_spin_button_set_value(GTK_SPIN_BUTTON(group.height),draftHeight/XOJ_UNITS[unitIndex].scale);gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(group.portrait),draftWidth<=draftHeight);gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(group.landscape),draftWidth>draftHeight);auto summary=(presetIndex<int(presets.size())?presets[presetIndex].name:std::string("Personalizado"))+"\n"+dimensions(draftWidth,draftHeight,unitIndex);gtk_label_set_text(GTK_LABEL(group.summary),summary.c_str());gtk_widget_queue_draw(group.preview);}
    int backgroundIndex=int(pageTypes.size());for(size_t i=0;i<pageTypes.size();++i)if(pageTypes[i]==draftBackground){backgroundIndex=int(i);break;}
    auto rgba=Util::rgb_to_GdkRGBA(draftColor);for(auto& group:colors){gtk_combo_box_set_active(GTK_COMBO_BOX(group.style),backgroundIndex);gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(group.color),&rgba);gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(group.future),forFuture);gtk_widget_set_sensitive(group.paint,colorEnabled);gtk_widget_queue_draw(group.preview);}
    for(auto& group:defaults){auto summary="Tamanho padrão: "+dimensions(templateModel.getPageWidth(),templateModel.getPageHeight(),unitIndex);gtk_label_set_text(GTK_LABEL(group.summary),summary.c_str());gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(group.copySize),templateModel.isCopyLastPageSize());gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(group.copyBackground),templateModel.isCopyLastPageSettings());}syncing=false;
}
void PageSettingsPanel::saveDefaults(){
    auto* control=window->getControl();control->getSettings()->setPageTemplate(templateModel.toString());auto type=templateModel.getPageInsertType();auto size=templateModel.isCopyLastPageSize()?std::optional<PaperSize>{}:std::optional<PaperSize>{PaperSize(templateModel)};window->getToolMenuHandler()->setDefaultNewPageType(type);window->getToolMenuHandler()->setDefaultNewPaperSize(size);control->getPageBackgroundChangeController()->setPaperSizeForNewPages(size);control->getSettings()->save();
}
void PageSettingsPanel::applySize(bool close){
    auto* control=window->getControl();auto page=control->getCurrentPage();if(!page||page->getBackgroundType().isPdfPage()){error("O formato desta página é definido pelo PDF.");return;}
    control->getPageBackgroundChangeController()->changeCurrentPageSize(PaperSize(draftWidth,draftHeight));control->getSettings()->setSizeUnitIndex(unitIndex);syncControls();error("Formato aplicado à página atual.");if(close)gtk_widget_hide(dialog);
}
void PageSettingsPanel::applyColor(){
    auto* control=window->getControl();auto page=control->getCurrentPage();if(!page||page->getBackgroundType().isSpecial())return;control->getPageBackgroundChangeController()->changeCurrentPageColor(draftColor);
    if(forFuture){templateModel.setBackgroundColor(draftColor);templateModel.setBackgroundType(page->getBackgroundType());templateModel.setCopyLastPageSettings(false);saveDefaults();}syncControls();error("Cor aplicada à página atual.");
}
void PageSettingsPanel::applyBackground(){
    if(draftBackground.isImagePage()){if(!draftImage.isEmpty()){window->getControl()->getPageBackgroundChangeController()->changeCurrentPageImageBackground(draftImage);readPage();error("Modelo aplicado à página atual.");}return;}
    if(draftBackground.isSpecial())return;
    window->getControl()->getPageBackgroundChangeController()->changeCurrentPageBackground(draftBackground);readPage();error("Fundo aplicado à página atual.");
}
