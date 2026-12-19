#include "MathConversionController.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include "control/Control.h"
#include "control/ToolHandler.h"
#include "control/TracosController.h"
#include "control/actions/ActionDatabase.h"
#include "gui/MainWindow.h"
#include "gui/DocumentTabs.h"
#include "gui/PageView.h"
#include "gui/inputdevices/PositionInputData.h"
#include "gui/XournalView.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/TexImage.h"
#include "model/XojPage.h"
#include "undo/TracosUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "util/PathUtil.h"
#include "view/StrokeView.h"

namespace {
std::string utf8(const fs::path& path) {auto text=path.u8string();return {text.begin(),text.end()};}
fs::path fromUtf8(const char* value) {return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(value)));}
std::string stringValue(GKeyFile* key,const char* group,const char* name) {auto* value=g_key_file_get_string(key,group,name,nullptr);std::string result=value?value:"";g_free(value);return result;}

}
struct MathConversionController::Job {
    std::weak_ptr<MathConversionController> owner;
    PageRef page;
    Layer* layer;
    std::vector<std::pair<const Stroke*,std::unique_ptr<Stroke>>> ink;
    fs::path folder;
    uint64_t revision;
    double left,top,scale;
    gint64 started=0;
};

MathConversionController::~MathConversionController() {reset();if(hideTimer)g_source_remove(hideTimer);if(status)g_signal_handlers_disconnect_by_data(status,this);}
void MathConversionController::installStatus(GtkOverlay* overlay) {
    status=gtk_info_bar_new_with_buttons("Cancelar",GTK_RESPONSE_CANCEL,nullptr);
    gtk_widget_set_halign(status,GTK_ALIGN_CENTER);gtk_widget_set_valign(status,GTK_ALIGN_START);
    gtk_widget_set_margin_top(status,84);gtk_widget_set_no_show_all(status,true);
    message=gtk_label_new("");gtk_label_set_line_wrap(GTK_LABEL(message),true);
    gtk_box_pack_start(GTK_BOX(gtk_info_bar_get_content_area(GTK_INFO_BAR(status))),message,true,true,8);
    gtk_widget_show(message);gtk_overlay_add_overlay(overlay,status);
    g_signal_connect(status,"destroy",G_CALLBACK((+[](GtkWidget*,gpointer data){auto* self=static_cast<MathConversionController*>(data);self->status=nullptr;self->message=nullptr;if(self->hideTimer){g_source_remove(self->hideTimer);self->hideTimer=0;}})),this);
    g_signal_connect(status,"response",G_CALLBACK((+[](GtkInfoBar*,int,gpointer data){auto* self=static_cast<MathConversionController*>(data);self->reset();self->notice("Conversão cancelada. Manuscrito preservado.");})),this);
}
void MathConversionController::notice(const char* text,bool persistent) {
    if(!status)return;
    if(hideTimer){g_source_remove(hideTimer);hideTimer=0;}
    gtk_label_set_text(GTK_LABEL(message),text);gtk_widget_show(status);
    if(!persistent)hideTimer=g_timeout_add_seconds(6,+[](gpointer data)->gboolean{auto* self=static_cast<MathConversionController*>(data);self->hideTimer=0;gtk_widget_hide(self->status);return G_SOURCE_REMOVE;},this);
}
void MathConversionController::reset() {
    ++revision;armed=false;
    if(!activeFolder.empty()){g_file_set_contents(utf8(activeFolder/"cancel").c_str(),"cancel",-1,nullptr);activeFolder.clear();}
    if(polling){g_source_remove(polling);polling=0;}
    if(control->getActionDatabase())control->getActionDatabase()->setActionState(Action::MATH_SELECTION,false);
}
void MathConversionController::historyChanged(){if(!applying){bool busy=polling!=0;reset();if(busy)notice("O documento mudou. Conversão cancelada; manuscrito preservado.");}}
void MathConversionController::toolChanged(){if((armed||polling)&&control->getToolHandler()->getToolType()!=TOOL_SELECT_RECT){reset();if(status)gtk_widget_hide(status);}}
bool MathConversionController::setEnabled(bool value) {
    reset();if(!value){if(status)gtk_widget_hide(status);return false;}
    auto* inbox=g_getenv("XOURNAL_WORKSPACE_INBOX");
    if(!inbox || !fs::is_directory(fromUtf8(inbox))){notice("Abra o editor dentro do Archey Notes para converter fórmulas.");return false;}
    control->getTracosController()->setEnabled(false);
    control->getActionDatabase()->setActionState(Action::TRACOS_TEXT,false);
    bool existing=control->getWindow()->getXournal()->getSelection()!=nullptr;
    control->selectTool(TOOL_SELECT_RECT);
    armed=true;control->getActionDatabase()->setActionState(Action::MATH_SELECTION,true);
    notice("Selecione uma fórmula manuscrita por vez com um retângulo.",true);
    if(existing)selectionFinished();
    return true;
}
void MathConversionController::selectionFinished() {
    if(!armed)return;
    auto* pending=new std::weak_ptr<MathConversionController>(weak_from_this());
    // Wait for native selection release/ownership transfers to finish on every input device.
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE,+[](gpointer data)->gboolean{
        if(auto self=static_cast<std::weak_ptr<MathConversionController>*>(data)->lock();self&&self->armed)self->convertSelection();
        return G_SOURCE_REMOVE;
    },pending,+[](gpointer data){delete static_cast<std::weak_ptr<MathConversionController>*>(data);});
}
void MathConversionController::convertSelection() {
    if(!armed)return;
    armed=false;control->getActionDatabase()->setActionState(Action::MATH_SELECTION,false);
    auto* selection=control->getWindow()->getXournal()->getSelection();
    if(!selection){notice("Nenhum traço selecionado. Nada foi alterado.");return;}
    std::vector<const Stroke*> selected;
    for(auto* element:selection->getElementsView())if(auto* stroke=dynamic_cast<const Stroke*>(element);stroke&&stroke->getToolType()==StrokeTool::PEN)selected.push_back(stroke);
    auto page=control->getCurrentPage();auto* layer=page->getSelectedLayer();
    control->clearSelection(); // Commit selection transforms before making immutable snapshots.
    if(selected.empty()){notice("Selecione traços feitos com a caneta. Nada foi alterado.");return;}
    auto job=std::make_unique<Job>();job->owner=weak_from_this();job->page=page;job->layer=layer;job->revision=revision;
    double left=page->getWidth(),top=page->getHeight(),right=0,bottom=0;
    for(auto* stroke:selected){
        if(std::none_of(layer->getElements().begin(),layer->getElements().end(),[&](auto& e){return e.get()==stroke;})){notice("Seleção mudou. Tente novamente.");return;}
        left=std::min(left,stroke->getX());top=std::min(top,stroke->getY());
        right=std::max(right,stroke->getX()+stroke->getElementWidth());bottom=std::max(bottom,stroke->getY()+stroke->getElementHeight());
        job->ink.emplace_back(stroke,stroke->cloneStroke());
    }
    if(right-left<1||bottom-top<1||selected.size()>2000){notice("Recorte inválido ou muito grande. Nada foi alterado.");return;}
    job->left=left-8;job->top=top-8;job->scale=std::min(3.0,4096.0/std::max(right-left+16,bottom-top+16));
    int width=int(std::ceil((right-left+16)*job->scale)),height=int(std::ceil((bottom-top+16)*job->scale));
    auto* uuid=g_uuid_string_random();
    job->folder=Util::getTmpDirSubfolder("math")/uuid;g_free(uuid);
    try{fs::create_directories(job->folder);}catch(...){notice("Não foi possível preparar a conversão.");return;}
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_RGB24,width,height);auto* cr=cairo_create(surface);
    cairo_set_source_rgb(cr,1,1,1);cairo_paint(cr);cairo_scale(cr,job->scale,job->scale);cairo_translate(cr,-job->left,-job->top);
    for(auto& item:job->ink){auto stroke=item.second->cloneStroke();stroke->setColor(Color(0xff000000));xoj::view::StrokeView(stroke.get()).draw(xoj::view::Context::createDefault(cr));}
    auto written=cairo_surface_write_to_png(surface,utf8(job->folder/"ink.png").c_str());cairo_destroy(cr);cairo_surface_destroy(surface);
    if(written!=CAIRO_STATUS_SUCCESS){notice("Falha ao preparar a imagem. Manuscrito preservado.");return;}
    auto inbox=fromUtf8(g_getenv("XOURNAL_WORKSPACE_INBOX"));
    auto token=utf8(job->folder.filename());auto queued=inbox/(token+".formula");auto temporary=inbox/(token+".formula-tmp");
    auto request=utf8(job->folder);
    if(!g_file_set_contents(utf8(temporary).c_str(),request.c_str(),-1,nullptr)){notice("Não foi possível enviar o recorte.");return;}
    try{fs::rename(temporary,queued);}catch(...){notice("Não foi possível enviar o recorte.");return;}
    activeFolder=job->folder;job->started=g_get_monotonic_time();
    notice("Convertendo a fórmula…",true);
    polling=g_timeout_add_full(G_PRIORITY_DEFAULT,100,+[](gpointer data)->gboolean{
        auto* job=static_cast<Job*>(data);auto self=job->owner.lock();if(!self||self->revision!=job->revision)return G_SOURCE_REMOVE;
        if(fs::is_regular_file(job->folder/"result.ini")){
            self->polling=0;self->activeFolder.clear();self->accept(*job);return G_SOURCE_REMOVE;
        }
        if(g_get_monotonic_time()-job->started>90000000){
            g_file_set_contents(utf8(job->folder/"cancel").c_str(),"cancel",-1,nullptr);
            self->polling=0;self->activeFolder.clear();self->notice("Tempo limite na conversão. Manuscrito preservado.");return G_SOURCE_REMOVE;
        }
        return G_SOURCE_CONTINUE;
    },job.release(),+[](gpointer data){delete static_cast<Job*>(data);});

}
void MathConversionController::accept(const Job& job) {
    if(control->getCurrentPage()!=job.page || (control->getDocumentTabs() && !control->getDocumentTabs()->isActive(control))){notice("A página ativa mudou. Manuscrito preservado.");return;}
    const auto& layers=job.page->getLayers();
    if(job.page->getSelectedLayer()!=job.layer){notice("A camada ativa mudou. Manuscrito preservado.");return;}
    if(std::find(layers.begin(),layers.end(),job.layer)==layers.end())return;
    auto& elements=job.layer->getElements();
    for(auto& item:job.ink){
        if(std::none_of(elements.begin(),elements.end(),[&](auto& e){return e.get()==item.first;}))return;
        auto& current=item.first->getPointVector();auto& old=item.second->getPointVector();
        if(current.size()!=old.size()||item.first->getWidth()!=item.second->getWidth())return;
        for(size_t i=0;i<old.size();++i)if(current[i].x!=old[i].x||current[i].y!=old[i].y||current[i].z!=old[i].z)return;
    }
    auto* key=g_key_file_new();if(!g_key_file_load_from_file(key,utf8(job.folder/"result.ini").c_str(),G_KEY_FILE_NONE,nullptr)){g_key_file_unref(key);notice("Resposta inválida. Manuscrito preservado.");return;}
    std::unique_ptr<GKeyFile,decltype(&g_key_file_unref)> result(key,g_key_file_unref);
    auto outcome=stringValue(key,"result","status");
    if(outcome=="ambiguous"){notice("A leitura ficou ambígua. Manuscrito preservado.");return;}
    if(outcome=="error"){
        auto encoded=stringValue(key,"result","message64");gsize length=0;auto* bytes=g_base64_decode(encoded.c_str(),&length);
        std::string error(reinterpret_cast<char*>(bytes),length);g_free(bytes);
        if(error.empty()||error.size()>500||!g_utf8_validate(error.c_str(),error.size(),nullptr))error="Falha na conversão. Manuscrito preservado.";
        notice(error.c_str());return;
    }
    if(outcome!="ok"){notice("Nenhuma fórmula detectada no recorte. Nada foi alterado.");return;}
    int count=g_key_file_get_integer(key,"result","count",nullptr);if(count<1||count>16)return;
    InsertionOrderRef refs;std::set<const Stroke*> consumed;std::vector<ElementPtr> formulas;
    for(int i=0;i<count;++i){
        auto group="formula"+std::to_string(i);
        double x=job.left+g_key_file_get_double(key,group.c_str(),"x",nullptr)/job.scale,y=job.top+g_key_file_get_double(key,group.c_str(),"y",nullptr)/job.scale;
        double w=g_key_file_get_double(key,group.c_str(),"width",nullptr)/job.scale,h=g_key_file_get_double(key,group.c_str(),"height",nullptr)/job.scale;
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(w)||!std::isfinite(h)||w<=0||h<=0||w>job.page->getWidth()+32||h>job.page->getHeight()+32)continue;
        std::vector<const Stroke*> inside;bool partial=false;
        for(auto& item:job.ink){auto* s=item.first;double l=s->getX(),t=s->getY(),r=l+s->getElementWidth(),b=t+s->getElementHeight();
            if(r<x||l>x+w||b<y||t>y+h)continue;
            if(l<x||r>x+w||t<y||b>y+h||consumed.contains(s)){partial=true;break;}inside.push_back(s);
        }
        if(partial||inside.empty())continue;
        // Recognition padding belongs to the input image, not to the page anchor.
        double inkLeft=inside.front()->getX(),inkTop=inside.front()->getY(),inkRight=inkLeft,inkBottom=inkTop;
        for(auto* stroke:inside){inkLeft=std::min(inkLeft,stroke->getX());inkTop=std::min(inkTop,stroke->getY());inkRight=std::max(inkRight,stroke->getX()+stroke->getElementWidth());inkBottom=std::max(inkBottom,stroke->getY()+stroke->getElementHeight());}
        x=inkLeft;y=inkTop;w=inkRight-inkLeft;h=inkBottom-inkTop;
        auto relative=fromUtf8(stringValue(key,group.c_str(),"pdf").c_str());
        auto file=(job.folder/relative).lexically_normal();if(relative.is_absolute()||file.parent_path().parent_path()!=job.folder||file.filename()!="formula.pdf"||!fs::is_regular_file(file))continue;
        gchar* bytes=nullptr;gsize length=0;if(!g_file_get_contents(utf8(file).c_str(),&bytes,&length,nullptr))continue;
        std::string pdf(bytes,length);g_free(bytes);if(length>4000000)continue;
        auto image=std::make_unique<TexImage>();GError* error=nullptr;bool loaded=image->loadData(std::move(pdf),&error);g_clear_error(&error);if(!loaded||!image->getPdf())continue;
        auto encoded=stringValue(key,group.c_str(),"tex64");gsize textLength=0;auto* decoded=g_base64_decode(encoded.c_str(),&textLength);
        std::string text(reinterpret_cast<char*>(decoded),textLength);g_free(decoded);if(text.empty()||text.size()>16000||!g_utf8_validate(text.c_str(),text.size(),nullptr))continue;
        image->setText(text);double naturalWidth=image->getElementWidth(),naturalHeight=image->getElementHeight();if(naturalWidth<=0||naturalHeight<=0)continue;
        double factor=std::min(w/naturalWidth,h/naturalHeight);
        image->setWidth(naturalWidth*factor);image->setHeight(naturalHeight*factor);image->setX(x);image->setY(y);
        for(auto* stroke:inside){consumed.insert(stroke);refs.emplace_back(stroke,job.layer->indexOf(stroke));}
        formulas.push_back(std::move(image));
    }
    if(formulas.empty()){notice("Nenhuma fórmula completa reconhecida. Manuscrito preservado.");return;}
    std::sort(refs.begin(),refs.end());std::vector<Element*> created;
    applying=true;auto* doc=control->getDocument();doc->lock();auto originals=job.layer->removeElementsAt(refs);
    for(auto& formula:formulas){created.push_back(formula.get());job.layer->addElement(std::move(formula));}doc->unlock();
    for(auto& original:refs)job.page->fireElementChanged(original.e);
    for(auto* formula:created)job.page->fireElementChanged(formula);
    control->getUndoRedoHandler()->addUndoAction(std::make_unique<TracosUndoAction>(job.page,job.layer,std::move(originals),std::move(created),"Converter manuscrito em fórmula"));
    applying=false;notice("Fórmula convertida. Ctrl+Z restaura o manuscrito.");
}

void MathConversionController::qaCommand(const std::string& operation) {
    auto* folder=g_getenv("XOURNAL_WORKSPACE_QA");if(!folder)return;
    auto page=control->getCurrentPage();auto* layer=page->getSelectedLayer();
    if(operation=="rect"){
        control->clearSelection();
        control->getActionDatabase()->fireActivateAction(Action::MATH_SELECTION);
        auto* view=control->getWindow()->getXournal()->getViewFor(control->getCurrentPageNo());
        double zoom=control->getWindow()->getXournal()->getZoom();
        PositionInputData start{};start.x=zoom;start.y=zoom;start.pressure=1;
        PositionInputData end{};end.x=(page->getWidth()-1)*zoom;end.y=(page->getHeight()-1)*zoom;end.pressure=1;
        view->onButtonPressEvent(start);view->onMotionNotifyEvent(end);view->onButtonReleaseEvent(end);
    }else if(operation=="select"){
        setEnabled(true);InsertionOrderRef refs;
        for(auto& element:layer->getElements())if(dynamic_cast<Stroke*>(element.get()))refs.emplace_back(element.get(),layer->indexOf(element.get()));
        auto* view=control->getWindow()->getXournal()->getViewFor(control->getCurrentPageNo());
        if(!refs.empty())control->getWindow()->getXournal()->setSelection(SelectionFactory::createFromElementsOnActiveLayer(control,page,view,std::move(refs)).release());
        selectionFinished();
    }else if(operation=="cancel")reset();
    else if(operation=="save"){
        auto file=control->getDocument()->getEvMetadataFilename();auto qa=fromUtf8(folder);
        if(fs::weakly_canonical(file.parent_path())==fs::weakly_canonical(qa))control->save([file,qa](bool ok){if(ok){std::error_code ec;fs::copy_file(file,qa/"saved.xopp",fs::copy_options::overwrite_existing,ec);}});
    }
    else if(operation=="undo")control->getActionDatabase()->fireActivateAction(Action::UNDO);
    else if(operation=="redo")control->getActionDatabase()->fireActivateAction(Action::REDO);
    auto* key=g_key_file_new();int strokes=0,formulas=0;
    for(auto& element:layer->getElements()){if(dynamic_cast<Stroke*>(element.get()))++strokes;if(auto* tex=dynamic_cast<TexImage*>(element.get())){++formulas;g_key_file_set_string(key,"state","latex",tex->getText().c_str());}}
    g_key_file_set_integer(key,"state","strokes",strokes);g_key_file_set_integer(key,"state","formulas",formulas);
    g_key_file_set_boolean(key,"state","busy",polling!=0);g_key_file_set_boolean(key,"state","armed",armed);
    if(message)g_key_file_set_string(key,"state","message",gtk_label_get_text(GTK_LABEL(message)));
    auto* text=g_key_file_to_data(key,nullptr,nullptr);g_key_file_unref(key);auto* file=g_build_filename(folder,"math-state.ini",nullptr);g_file_set_contents(file,text,-1,nullptr);g_free(file);g_free(text);
}
