// Render page backgrounds for the Electron interface using the editor's own views.
#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <glib.h>
#include <cairo.h>
#include "control/pagetype/PageTypeHandler.h"
#include "model/BackgroundImage.h"
#include "view/background/BackgroundView.h"
#include "view/background/ImageBackgroundView.h"
#include "util/PathUtil.h"

int main(int argc,char** argv){
    if(argc!=3)return 2;
    auto* key=g_key_file_new();GError* error=nullptr;
    if(!g_key_file_load_from_file(key,argv[1],G_KEY_FILE_NONE,&error)){g_clear_error(&error);g_key_file_unref(key);return 2;}
    double width=g_key_file_get_double(key,"page","width",nullptr),height=g_key_file_get_double(key,"page","height",nullptr);
    if(!std::isfinite(width)||!std::isfinite(height)||width<10||height<10||width>20000||height>20000){g_key_file_unref(key);return 2;}
    auto string=[&](const char* name){auto* value=g_key_file_get_string(key,"page",name,nullptr);std::string result=value?value:"";g_free(value);return result;};
    auto type=string("format");PageType pageType(PageTypeHandler::getPageTypeFormatForString(type));pageType.config=string("config");
    Color color(static_cast<uint32_t>(g_key_file_get_uint64(key,"page","color",nullptr)));
    double scale=std::min(720./width,900./height);
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,std::max(1,int(std::ceil(width*scale))),std::max(1,int(std::ceil(height*scale))));
    auto* cr=cairo_create(surface);cairo_scale(cr,scale,scale);cairo_rectangle(cr,0,0,width,height);cairo_clip(cr);
    cairo_set_source_rgb(cr,1,1,1);cairo_paint(cr);
    std::unique_ptr<xoj::view::BackgroundView> view;
    BackgroundImage image; // ImageBackgroundView retains a reference until draw() completes.
    if(type=="image"){
        image.loadFile(Util::fromGFilename(string("image").c_str()),&error);
        if(error){g_clear_error(&error);cairo_destroy(cr);cairo_surface_destroy(surface);g_key_file_unref(key);return 3;}
        view=std::make_unique<xoj::view::ImageBackgroundView>(width,height,image);
    }else if(!pageType.isSpecial())view=xoj::view::BackgroundView::createRuled(width,height,color,pageType,1.5);
    if(view)view->draw(cr);
    auto status=cairo_surface_write_to_png(surface,argv[2]);cairo_destroy(cr);cairo_surface_destroy(surface);g_key_file_unref(key);
    return status==CAIRO_STATUS_SUCCESS?0:4;
}
