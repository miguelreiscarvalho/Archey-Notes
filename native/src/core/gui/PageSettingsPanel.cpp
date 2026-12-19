#include "PageSettingsPanel.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <vector>
#include "MainWindow.h"
#include "control/Control.h"
#include "control/PageBackgroundChangeController.h"
#include "model/BackgroundImage.h"
#include "model/XojPage.h"
#include "util/PathUtil.h"

namespace {
std::string utf8(const fs::path& path){auto text=path.u8string();return {text.begin(),text.end()};}
void fail(GError* error){std::string message=error?error->message:"Não foi possível processar a imagem.";g_clear_error(&error);throw std::runtime_error(message);}
bool containsAction(GMenuModel* model,const char* action){
    for(int i=0;i<g_menu_model_get_n_items(model);++i){
        gchar* found=nullptr;g_menu_model_get_item_attribute(model,i,G_MENU_ATTRIBUTE_ACTION,"s",&found);
        bool match=g_strcmp0(found,action)==0;g_free(found);if(match)return true;
        for(auto link:{G_MENU_LINK_SECTION,G_MENU_LINK_SUBMENU})if(auto* child=g_menu_model_get_item_link(model,i,link)){
            match=containsAction(child,action);g_object_unref(child);if(match)return true;
        }
    }return false;
}
GMenuModel* pageMenu(GMenuModel* root){
    for(int i=0;i<g_menu_model_get_n_items(root);++i)if(auto* sub=g_menu_model_get_item_link(root,i,G_MENU_LINK_SUBMENU)){
        if(containsAction(sub,"win.paper-format"))return sub;
        g_object_unref(sub);
    }return nullptr;
}
void watchActions(GMenuModel* model,GActionMap* map,GtkWidget* dialog,std::vector<GObject*>& observed){
    for(int i=0;i<g_menu_model_get_n_items(model);++i){
        gchar* action=nullptr;g_menu_model_get_item_attribute(model,i,G_MENU_ATTRIBUTE_ACTION,"s",&action);
        if(action&&g_str_has_prefix(action,"win.")&&!g_str_equal(action,"win.page-settings"))if(auto* object=g_action_map_lookup_action(map,action+4)){
            if(std::find(observed.begin(),observed.end(),G_OBJECT(object))==observed.end()){
                g_object_ref(object);observed.push_back(G_OBJECT(object));
                g_signal_connect_swapped(object,"activate",G_CALLBACK(gtk_widget_hide),dialog);
            }
        }
        g_free(action);
        for(auto link:{G_MENU_LINK_SECTION,G_MENU_LINK_SUBMENU})if(auto* child=g_menu_model_get_item_link(model,i,link)){watchActions(child,map,dialog,observed);g_object_unref(child);}
    }
}
void checkImage(const fs::path& path,size_t byteLimit){
    if(fs::file_size(path)>byteLimit)throw std::runtime_error("A imagem excede o limite de tamanho permitido.");
    int width=0,height=0;auto filename=utf8(path);
    auto* format=gdk_pixbuf_get_file_info(filename.c_str(),&width,&height);
    if(!format||width<1||height<1||double(width)*height>32000000)throw std::runtime_error("Use uma imagem raster válida com até 32 megapixels.");
    gchar* kind=gdk_pixbuf_format_get_name(format);
    bool raster=kind&&(g_str_equal(kind,"png")||g_str_equal(kind,"jpeg")||g_str_equal(kind,"bmp")||g_str_equal(kind,"webp")||g_str_equal(kind,"tiff"));g_free(kind);
    if(!raster)throw std::runtime_error("Formato não suportado. Use PNG, JPEG, BMP, WebP ou TIFF.");
}
GdkPixbuf* loadImage(const fs::path& path){
    checkImage(path,32*1024*1024);
    auto filename=utf8(path);
    GError* error=nullptr;auto* source=gdk_pixbuf_new_from_file(filename.c_str(),&error);if(!source)fail(error);
    auto* oriented=gdk_pixbuf_apply_embedded_orientation(source);g_object_unref(source);
    if(!oriented)throw std::runtime_error("Não foi possível orientar a imagem.");
    return oriented;
}
void savePng(GdkPixbuf* pixbuf,const fs::path& path){
    gchar* bytes=nullptr;gsize size=0;GError* error=nullptr;
    if(!gdk_pixbuf_save_to_buffer(pixbuf,&bytes,&size,"png",&error,nullptr))fail(error);
    bool saved=g_file_set_contents(utf8(path).c_str(),bytes,size,&error);g_free(bytes);if(!saved)fail(error);
}
struct ImportJob{fs::path source,directory;std::string title;};
void importWorker(GTask* task,gpointer,gpointer data,GCancellable*){
    auto* job=static_cast<ImportJob*>(data);
    try{
        std::unique_ptr<GdkPixbuf,decltype(&g_object_unref)> image(loadImage(job->source),g_object_unref);
        fs::create_directories(job->directory);
        auto* uuid=g_uuid_string_random();auto folder=job->directory/uuid;g_free(uuid);
        if(!fs::create_directory(folder))throw std::runtime_error("Não foi possível criar o modelo.");
        savePng(image.get(),folder/"image.png");
        double scale=std::min(128.0/gdk_pixbuf_get_width(image.get()),164.0/gdk_pixbuf_get_height(image.get()));
        scale=std::min(1.0,scale);
        auto* preview=gdk_pixbuf_scale_simple(image.get(),std::max(1,int(gdk_pixbuf_get_width(image.get())*scale)),std::max(1,int(gdk_pixbuf_get_height(image.get())*scale)),GDK_INTERP_BILINEAR);
        if(!preview)throw std::runtime_error("Não foi possível gerar a miniatura.");
        std::unique_ptr<GdkPixbuf,decltype(&g_object_unref)> thumbnail(preview,g_object_unref);
        savePng(thumbnail.get(),folder/"thumbnail.png");
        auto* metadata=g_key_file_new();g_key_file_set_string(metadata,"template","name",job->title.c_str());
        auto* text=g_key_file_to_data(metadata,nullptr,nullptr);g_key_file_unref(metadata);
        GError* error=nullptr;bool saved=g_file_set_contents(utf8(folder/"metadata.ini").c_str(),text,-1,&error);g_free(text);if(!saved)fail(error);
        g_task_return_boolean(task,true);
    }catch(const std::exception& error){g_task_return_new_error(task,G_IO_ERROR,G_IO_ERROR_FAILED,"%s",error.what());}
}
}

PageSettingsPanel::PageSettingsPanel(MainWindow* window):window(window),directory(Util::getConfigFolder()/"user-page-templates"){}
PageSettingsPanel::~PageSettingsPanel(){
    for(auto* object:observed){g_signal_handlers_disconnect_by_data(object,dialog);g_object_unref(object);}
    if(confirmation){g_signal_handlers_disconnect_by_data(confirmation,this);gtk_widget_destroy(confirmation);}
    if(chooser){g_signal_handlers_disconnect_by_data(chooser,this);gtk_widget_destroy(chooser);}
    if(dialog){g_object_set_data(G_OBJECT(dialog),"page-settings-owner",nullptr);gtk_widget_destroy(dialog);}
}
void PageSettingsPanel::error(const std::string& message){gtk_label_set_text(GTK_LABEL(status),message.c_str());writeQaState();}
void PageSettingsPanel::actionButton(GtkWidget* box,const char* label,const char* action){
    auto* button=gtk_button_new_with_label(label);actions.emplace_back(button,action);
    g_object_set_data_full(G_OBJECT(button),"native-action",g_strdup(action),g_free);
    g_signal_connect(button,"clicked",G_CALLBACK((+[](GtkButton* button,gpointer data){
        auto* self=static_cast<PageSettingsPanel*>(data);
        auto* action=static_cast<const char*>(g_object_get_data(G_OBJECT(button),"native-action"));
        gtk_widget_hide(self->dialog);
        g_action_group_activate_action(G_ACTION_GROUP(self->window->getWindow()),action,nullptr);
    })),this);
    gtk_box_pack_start(GTK_BOX(box),button,false,false,0);
}
GtkWidget* PageSettingsPanel::nativeMenu(){
    auto* all=gtk_menu_button_new();gtk_button_set_label(GTK_BUTTON(all),"Todas as opções nativas de página");
    if(auto* model=pageMenu(window->getMenuModel())){gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(all),model);watchActions(model,G_ACTION_MAP(window->getWindow()),dialog,observed);g_object_unref(model);}else gtk_widget_set_sensitive(all,false);
    return all;
}
GtkWidget* PageSettingsPanel::buildUserContent(){
    auto* user=gtk_box_new(GTK_ORIENTATION_VERTICAL,10);gtk_container_set_border_width(GTK_CONTAINER(user),14);
    auto* row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);name=gtk_entry_new();gtk_entry_set_max_length(GTK_ENTRY(name),80);gtk_entry_set_placeholder_text(GTK_ENTRY(name),"Nome do modelo (opcional)");
    importButton=gtk_button_new_with_label("Importar imagem…");gtk_box_pack_start(GTK_BOX(row),name,true,true,0);gtk_box_pack_start(GTK_BOX(row),importButton,false,false,0);gtk_box_pack_start(GTK_BOX(user),row,false,false,0);
    auto* formats=gtk_label_new("PNG, JPEG, BMP, WebP ou TIFF · até 32 MB / 32 megapixels");gtk_label_set_line_wrap(GTK_LABEL(formats),true);gtk_label_set_xalign(GTK_LABEL(formats),0);gtk_box_pack_start(GTK_BOX(user),formats,false,false,0);
    g_signal_connect(importButton,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){static_cast<PageSettingsPanel*>(self)->chooseImage();})),this);
    auto* scroll=gtk_scrolled_window_new(nullptr,nullptr);gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(scroll,420,260);gallery=gtk_flow_box_new();gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(gallery),GTK_SELECTION_SINGLE);gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(gallery),4);gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(gallery),10);gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(gallery),10);
    gtk_container_add(GTK_CONTAINER(scroll),gallery);gtk_box_pack_start(GTK_BOX(user),scroll,true,true,0);
    g_signal_connect(gallery,"selected-children-changed",G_CALLBACK((+[](GtkFlowBox* box,gpointer data){auto* self=static_cast<PageSettingsPanel*>(data);auto* children=gtk_flow_box_get_selected_children(box);self->selected.clear();if(children){auto* path=static_cast<const char*>(g_object_get_data(G_OBJECT(children->data),"template-image"));if(path)self->selected=fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(path)));}g_list_free(children);if(!self->selected.empty())self->selectModel(self->selected);gtk_widget_set_sensitive(self->apply,!self->selected.empty());gtk_widget_set_sensitive(self->remove,!self->selected.empty());})),this);
    status=gtk_label_new("");gtk_label_set_line_wrap(GTK_LABEL(status),true);gtk_label_set_xalign(GTK_LABEL(status),0);
    apply=gtk_button_new_with_label("Aplicar na página atual");gtk_widget_set_sensitive(apply,false);auto* buttons=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);gtk_box_pack_start(GTK_BOX(user),buttons,false,false,0);gtk_box_pack_start(GTK_BOX(buttons),apply,true,true,0);
    remove=gtk_button_new_with_label("Excluir modelo");gtk_widget_set_sensitive(remove,false);gtk_box_pack_start(GTK_BOX(buttons),remove,false,false,0);
    g_signal_connect(remove,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){static_cast<PageSettingsPanel*>(self)->deleteSelected();})),this);
    g_signal_connect(apply,"clicked",G_CALLBACK((+[](GtkButton*,gpointer self){static_cast<PageSettingsPanel*>(self)->applySelected();})),this);
    gtk_style_context_add_class(gtk_widget_get_style_context(user),"ps-card");
    return user;
}
void PageSettingsPanel::reload(){
    syncing=true;if(modelChoice){gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(modelChoice));gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(modelChoice),"Escolher modelo do usuário…");gtk_combo_box_set_active(GTK_COMBO_BOX(modelChoice),0);}modelPaths.clear();
    selected.clear();gtk_widget_set_sensitive(apply,false);gtk_widget_set_sensitive(remove,false);
    auto* children=gtk_container_get_children(GTK_CONTAINER(gallery));for(auto* item=children;item;item=item->next)gtk_widget_destroy(GTK_WIDGET(item->data));g_list_free(children);
    size_t count=0;std::error_code ec;
    if(fs::exists(directory,ec))for(const auto& entry:fs::directory_iterator(directory,ec)){
        if(entry.is_symlink(ec)||!entry.is_directory(ec))continue;
        auto metadata=entry.path()/"metadata.ini";auto* key=g_key_file_new();
        if(!g_key_file_load_from_file(key,utf8(metadata).c_str(),G_KEY_FILE_NONE,nullptr)){g_key_file_unref(key);continue;}
        gchar* title=g_key_file_get_string(key,"template","name",nullptr);g_key_file_unref(key);if(!title||!g_utf8_validate(title,-1,nullptr)){g_free(title);continue;}
        auto* thumbnail=gdk_pixbuf_new_from_file_at_scale(utf8(entry.path()/"thumbnail.png").c_str(),128,164,true,nullptr);
        if(!thumbnail){g_free(title);continue;}
        auto* tile=gtk_box_new(GTK_ORIENTATION_VERTICAL,6);auto* image=gtk_image_new_from_pixbuf(thumbnail);g_object_unref(thumbnail);gtk_box_pack_start(GTK_BOX(tile),image,false,false,0);
        if(modelChoice){gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(modelChoice),title);modelPaths.push_back(entry.path()/"image.png");}
        auto* label=gtk_label_new(title);gtk_label_set_max_width_chars(GTK_LABEL(label),18);gtk_label_set_ellipsize(GTK_LABEL(label),PANGO_ELLIPSIZE_END);gtk_widget_set_tooltip_text(tile,title);g_free(title);gtk_box_pack_start(GTK_BOX(tile),label,false,false,0);
        auto* child=gtk_flow_box_child_new();gtk_container_set_border_width(GTK_CONTAINER(child),8);gtk_container_add(GTK_CONTAINER(child),tile);
        g_object_set_data_full(G_OBJECT(child),"template-image",g_strdup(utf8(entry.path()/"image.png").c_str()),g_free);gtk_flow_box_insert(GTK_FLOW_BOX(gallery),child,-1);++count;
    }
    syncing=false;gtk_widget_show_all(gallery);error(count?"O modelo substitui o fundo da página atual. O tamanho e as anotações serão mantidos.":"Nenhum modelo do usuário. Importe uma imagem para começar.");
}
void PageSettingsPanel::show(){
    try{if(!dialog)build();readPage();for(auto& [button,action]:actions)gtk_widget_set_sensitive(button,g_action_group_get_action_enabled(G_ACTION_GROUP(window->getWindow()),action.c_str()));if(!importing)reload();gtk_window_present(GTK_WINDOW(dialog));}catch(const std::exception& exception){if(status)error(exception.what());}
}
void PageSettingsPanel::chooseImage(){
    if(importing||chooser)return;
    chooser=gtk_file_chooser_dialog_new("Importar modelo de página",GTK_WINDOW(dialog),GTK_FILE_CHOOSER_ACTION_OPEN,"Cancelar",GTK_RESPONSE_CANCEL,"Importar",GTK_RESPONSE_ACCEPT,nullptr);
    gtk_window_set_modal(GTK_WINDOW(chooser),true);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(chooser),true);
    gtk_window_set_position(GTK_WINDOW(chooser),GTK_WIN_POS_CENTER_ON_PARENT);
    auto* filter=gtk_file_filter_new();gtk_file_filter_set_name(filter,"Imagens (PNG, JPEG, BMP, WebP, TIFF)");for(auto* mime:{"image/png","image/jpeg","image/bmp","image/webp","image/tiff"})gtk_file_filter_add_mime_type(filter,mime);gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(chooser),filter);
    g_signal_connect(chooser,"response",G_CALLBACK((+[](GtkDialog* chooser,int response,gpointer data){
        auto* self=static_cast<PageSettingsPanel*>(data);
        if(response==GTK_RESPONSE_ACCEPT){
            auto* file=gtk_file_chooser_get_file(GTK_FILE_CHOOSER(chooser));
            if(!file){self->error("Selecione uma imagem.");self->chooser=nullptr;gtk_widget_destroy(GTK_WIDGET(chooser));return;}
            auto source=Util::fromGFile(file);g_object_unref(file);
            std::string title=gtk_entry_get_text(GTK_ENTRY(self->name));if(title.empty())title=utf8(source.stem());
            self->importing=true;gtk_widget_set_sensitive(self->importButton,false);self->error("Importando modelo…");
            auto* task=g_task_new(self->dialog,nullptr,+[](GObject* object,GAsyncResult* result,gpointer){
                auto* self=static_cast<PageSettingsPanel*>(g_object_get_data(object,"page-settings-owner"));GError* error=nullptr;bool ok=g_task_propagate_boolean(G_TASK(result),&error);
                if(self){self->importing=false;gtk_widget_set_sensitive(self->importButton,true);try{if(ok){self->reload();fs::path newest;fs::file_time_type latest{};for(const auto& file:self->modelPaths){auto time=fs::last_write_time(file);if(newest.empty()||time>latest){newest=file;latest=time;}}if(!newest.empty())self->selectModel(newest);gtk_stack_set_visible_child_name(GTK_STACK(self->stack),"page");gtk_entry_set_text(GTK_ENTRY(self->name),"");self->error("Modelo salvo. Confira a prévia e aplique à página.");}else self->error(error?error->message:"Falha ao importar o modelo.");}catch(const std::exception& exception){self->error(exception.what());}}g_clear_error(&error);
            },nullptr);
            g_task_set_task_data(task,new ImportJob{source,self->directory,title},+[](gpointer data){delete static_cast<ImportJob*>(data);});g_task_run_in_thread(task,importWorker);g_object_unref(task);
        }
        self->chooser=nullptr;gtk_widget_destroy(GTK_WIDGET(chooser));
    })),this);gtk_window_present(GTK_WINDOW(chooser));
}
void PageSettingsPanel::selectModel(const fs::path& path){
    try{checkImage(path,128*1024*1024);BackgroundImage image;GError* err=nullptr;image.loadFile(path,&err);if(err)fail(err);draftImage=std::move(image);draftBackground=PageType(PageTypeFormat::Image);selected=path;gtk_widget_set_sensitive(apply,true);gtk_widget_set_sensitive(remove,true);syncControls();}
    catch(const std::exception& exception){error(exception.what());}
}
void PageSettingsPanel::applySelected(){
    if(selected.empty())return;
    try{
        checkImage(selected,128*1024*1024);
        BackgroundImage image;GError* error=nullptr;image.loadFile(selected,&error);if(error)fail(error);
        window->getControl()->getPageBackgroundChangeController()->changeCurrentPageImageBackground(std::move(image));readPage();this->error("Modelo aplicado ao fundo da página atual.");
    }catch(const std::exception& exception){error(exception.what());}
}

void PageSettingsPanel::deleteSelected(){
    if(selected.empty()||confirmation)return;
    confirmation=gtk_message_dialog_new(GTK_WINDOW(dialog),GTK_DIALOG_MODAL,GTK_MESSAGE_QUESTION,GTK_BUTTONS_NONE,"Excluir este modelo da galeria?");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(confirmation),"A imagem original e os fundos já aplicados às páginas serão preservados.");
    gtk_dialog_add_buttons(GTK_DIALOG(confirmation),"Cancelar",GTK_RESPONSE_CANCEL,"Excluir modelo",GTK_RESPONSE_ACCEPT,nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(confirmation),GTK_RESPONSE_CANCEL);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(confirmation),true);
    g_signal_connect(confirmation,"response",G_CALLBACK((+[](GtkDialog* prompt,int response,gpointer data){
        auto* self=static_cast<PageSettingsPanel*>(data);
        if(response==GTK_RESPONSE_ACCEPT)try{
            auto folder=self->selected.parent_path();
            if(self->selected.filename()!= "image.png"||fs::is_symlink(folder)||fs::canonical(folder.parent_path())!=fs::canonical(self->directory))throw std::runtime_error("Modelo fora da biblioteca do usuário.");
            // Retain a recoverable copy, outside the gallery, without touching imported originals.
            auto trash=self->directory/".trash";
            if(fs::is_symlink(trash))throw std::runtime_error("Diretório de recuperação inválido.");
            fs::create_directories(trash);
            auto* uuid=g_uuid_string_random();auto target=trash/uuid;g_free(uuid);
            fs::rename(folder,target);
            self->reload();self->error("Modelo excluído da galeria.");
        }catch(const std::exception& exception){self->error(exception.what());}
        self->confirmation=nullptr;gtk_widget_destroy(GTK_WIDGET(prompt));self->writeQaState();
    })),this);
    gtk_window_present(GTK_WINDOW(confirmation));
}

void PageSettingsPanel::writeQaState(){
    auto* folder=g_getenv("XOURNAL_WORKSPACE_QA");if(!folder)return;
    auto* key=g_key_file_new();g_key_file_set_boolean(key,"panel","visible",dialog&&gtk_widget_get_visible(dialog));g_key_file_set_boolean(key,"panel","chooser",chooser&&gtk_widget_get_visible(chooser));g_key_file_set_boolean(key,"panel","importing",importing);
    auto* grab=gtk_grab_get_current();g_key_file_set_boolean(key,"panel","chooserGrab",chooser&&grab&&(grab==chooser||gtk_widget_is_ancestor(grab,chooser)));
    if(gallery){auto* children=gtk_container_get_children(GTK_CONTAINER(gallery));g_key_file_set_integer(key,"panel","models",g_list_length(children));g_list_free(children);}
    if(chooser){auto* chosen=gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));if(chosen){g_key_file_set_string(key,"panel","chosen",chosen);g_free(chosen);}auto* current=gtk_file_chooser_get_current_folder(GTK_FILE_CHOOSER(chooser));if(current){g_key_file_set_string(key,"panel","folder",current);g_free(current);}}
    if(status)g_key_file_set_string(key,"panel","status",gtk_label_get_text(GTK_LABEL(status)));
    auto page=window->getControl()->getCurrentPage();if(page){g_key_file_set_boolean(key,"panel","imageBackground",page->getBackgroundType().isImagePage());g_key_file_set_double(key,"panel","width",page->getWidth());g_key_file_set_double(key,"panel","height",page->getHeight());}
    auto* text=g_key_file_to_data(key,nullptr,nullptr);g_key_file_unref(key);auto* filename=g_build_filename(folder,"page-state.ini",nullptr);g_file_set_contents(filename,text,-1,nullptr);g_free(filename);g_free(text);
}
void PageSettingsPanel::qaCommand(const std::string& operation){
    if(!g_getenv("XOURNAL_WORKSPACE_QA"))return;
    if(operation=="show"){show();gtk_stack_set_visible_child_name(GTK_STACK(stack),"page");}
    else if(operation.starts_with("style:")){auto index=std::stoul(operation.substr(6));if(index<pageTypes.size()){draftBackground=pageTypes[index];syncControls();}}
    else if(operation.starts_with("model:")){auto index=std::stoul(operation.substr(6));if(index<modelPaths.size())selectModel(modelPaths[index]);}
    else if(operation=="landscape"){if(draftWidth<draftHeight)std::swap(draftWidth,draftHeight);syncControls();}
    else if(operation=="panel-screenshot"&&dialog){auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,gtk_widget_get_allocated_width(dialog),gtk_widget_get_allocated_height(dialog));auto* cr=cairo_create(surface);gtk_widget_draw(dialog,cr);cairo_destroy(cr);auto file=fs::path(g_getenv("XOURNAL_WORKSPACE_QA"))/"native-page-panel.png";cairo_surface_write_to_png(surface,utf8(file).c_str());cairo_surface_destroy(surface);}
    else if(operation=="preview"&&fullPreview){
        auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,gtk_widget_get_allocated_width(fullPreview),gtk_widget_get_allocated_height(fullPreview));
        auto* cr=cairo_create(surface);preview(cr,fullPreview,true);cairo_destroy(cr);
        auto file=fs::path(g_getenv("XOURNAL_WORKSPACE_QA"))/"native-page-preview.png";cairo_surface_write_to_png(surface,utf8(file).c_str());cairo_surface_destroy(surface);
    }
    else if(operation=="choose"){show();chooseImage();}
    else if(operation=="cancel"&&chooser)gtk_dialog_response(GTK_DIALOG(chooser),GTK_RESPONSE_CANCEL);
    else if(operation.starts_with("folder:")&&chooser)gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser),operation.c_str()+7);
    else if(operation.starts_with("select:")&&chooser){auto file=fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(operation.c_str()+7)));gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(chooser),utf8(file).c_str());}
    else if(operation=="accept"&&chooser)gtk_dialog_response(GTK_DIALOG(chooser),GTK_RESPONSE_ACCEPT);
    else if(operation=="apply"&&gallery){auto* child=gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(gallery),0);if(child)gtk_flow_box_select_child(GTK_FLOW_BOX(gallery),child);applySelected();}
    else if(operation=="delete"){auto* child=gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(gallery),0);if(child)gtk_flow_box_select_child(GTK_FLOW_BOX(gallery),child);deleteSelected();}
    else if(operation=="delete-confirm"&&confirmation)gtk_dialog_response(GTK_DIALOG(confirmation),GTK_RESPONSE_ACCEPT);
    else if(operation=="delete-cancel"&&confirmation)gtk_dialog_response(GTK_DIALOG(confirmation),GTK_RESPONSE_CANCEL);
    else if(operation=="close"&&dialog)gtk_widget_hide(dialog);
    writeQaState();
}
