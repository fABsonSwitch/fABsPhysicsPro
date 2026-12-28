#pragma once
#include "GuiLayer.h"
#include "mc/client/gui/CaretMeasureData.h"
#include "mc/client/gui/TextMeasureData.h"
#include "mc/client/gui/UITextureInfoPtr.h"
#include "mc/client/gui/controls/NinesliceInfo.h"
#include "mc/deps/renderer/MatrixStack.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/deps/core/math/Color.h"
#include "mc/deps/input/RectangleArea.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include <glm/mat4x4.hpp>
#include <string>
#include <variant>

namespace physics_pro::gui {
// Forwards every call to the game's context. Images and text inside a moving
// row are held until the game flushes the batch, then drawn under its pose.
class RowContext final : public ::UIRenderContext {
    using Color=::mce::Color;
    using Area=::RectangleArea;
    struct Image {::mce::ClientTexture const* texture;glm::vec2 position,size,uv,uvSize;bool corrected;};
    struct Slices {::mce::ClientTexture const* texture;::NinesliceInfo info;};
    struct Text {
        ::Font* font;
        float area[4];
        std::string text;
        Color color;
        float alpha;
        ::ui::TextAlignment alignment;
        float size,padding;
        bool shadow,symbols,hyphen;
        ::ui::TextAlignment dataAlignment;
        int caret;
        bool caretShown;
    };
    ::UIRenderContext& real;
    ::ScreenContext& screen;
    std::span<Body const> rows;
    Queue<std::variant<Image,Slices>> images;
    Queue<Text> texts;
    int shared=0;
    bool failed=false;

    static Rect rect(glm::vec2 p,glm::vec2 s) {return {{p.x,p.y},{s.x,s.y}};}
    static Rect rect(Area const& a) {return {{a._x0,a._y0},{double(a._x1)-a._x0,double(a._y1)-a._y0}};}
    static Rect rect(::NinesliceInfo const& info) {
        Point low{1.e9,1.e9},high{-1.e9,-1.e9};
        auto add=[&](::ImageInfo const& part){
            auto const p=part.mPosition.get(),s=part.mSize.get();
            if(!(s.x>0 && s.y>0)) return;
            low={std::min(low.x,double(p.x)),std::min(low.y,double(p.y))};
            high={std::max(high.x,double(p.x)+s.x),std::max(high.y,double(p.y)+s.y)};
        };
        for(auto* part:{&info.mTopLeft,&info.mTopRight,&info.mBottomLeft,&info.mBottomRight}) add(part->get());
        for(auto* parts:{&info.mLeft,&info.mTop,&info.mRight,&info.mBottom,&info.mMiddle})
            for(auto const& part:parts->get()) add(part);
        if(low.x>high.x) return {{NAN,NAN},{}};
        return {low,high-low};
    }
    std::optional<size_t> find(Rect const& r,Draw kind) const {
        return shared?std::nullopt:owner(rows,r,kind);
    }
    template<class F> void posed(size_t row,F&& draw) {
        auto& stack=screen.camera.worldMatrixStack.get();
        // Without a usable matrix the row is drawn upright in its native place
        // and the layer is closed before the next frame.
        if(stack.stack->empty() || screen.tessellator.mTessellating) {failed=true;draw();return;}
        auto const m=affine(rows[row]);
        glm::mat4 local(1.f);
        local[0][0]=float(m.a);local[0][1]=float(m.b);
        local[1][0]=float(m.c);local[1][1]=float(m.d);
        local[3][0]=float(m.tx);local[3][1]=float(m.ty);
        glm::mat4 const world=*stack.top()._m*local;
        auto const scope=stack.push(false);
        *stack.getTop()._m=world;
        draw();
    }
    void keep(::Font* font,Area const& a,std::string text,Color const& color,float alpha,::ui::TextAlignment alignment,
              ::TextMeasureData const& t,::CaretMeasureData const& c,size_t row) {
        texts.add(row,{font,{a._x0,a._x1,a._y0,a._y1},std::move(text),color,alpha,alignment,t.fontSize,t.linePadding,
                       t.renderShadow,t.showColorSymbol,t.hideHyphen,t.alignment,c.position,c.shouldRender});
    }

public:
    RowContext(::UIRenderContext& to,::ScreenContext& where,std::span<Body const> moving)
        :real(to),screen(where),rows(moving) {}
    bool usable() const {return !failed;}

    void drawDebugText(Area const& a,std::string&& text,Color const& color,float alpha,::ui::TextAlignment align,
                       ::TextMeasureData const& t,::CaretMeasureData const& c) override {
        if(auto row=find(rect(a),Draw::Text)) keep(nullptr,a,std::move(text),color,alpha,align,t,c,*row);
        else real.drawDebugText(a,std::move(text),color,alpha,align,t,c);
    }
    void drawText(::Font& font,Area const& a,std::string&& text,Color const& color,float alpha,::ui::TextAlignment align,
                  ::TextMeasureData const& t,::CaretMeasureData const& c) override {
        if(auto row=find(rect(a),Draw::Text)) keep(&font,a,std::move(text),color,alpha,align,t,c,*row);
        else real.drawText(font,a,std::move(text),color,alpha,align,t,c);
    }
    void drawText(::Font& font,Area const& a,std::string_view text,Color const& color,float alpha,::ui::TextAlignment align,
                  ::TextMeasureData const& t,::CaretMeasureData const& c) override {
        if(auto row=find(rect(a),Draw::Text)) keep(&font,a,std::string(text),color,alpha,align,t,c,*row);
        else real.drawText(font,a,text,color,alpha,align,t,c);
    }
    void flushText(float delta,std::optional<float> obfuscate) override {
        real.flushText(delta,obfuscate);
        texts.drain([&](size_t row,auto run){
            posed(row,[&]{
                for(auto& [_,t]:run) {
                    Area const a{t.area[0],t.area[1],t.area[2],t.area[3]};
                    ::TextMeasureData const data{t.size,t.padding,t.shadow,t.symbols,t.hyphen,t.dataAlignment};
                    ::CaretMeasureData const caret{t.caret,t.caretShown};
                    if(t.font) real.drawText(*t.font,a,std::move(t.text),t.color,t.alpha,t.alignment,data,caret);
                    else real.drawDebugText(a,std::move(t.text),t.color,t.alpha,t.alignment,data,caret);
                }
                real.flushText(0.f,obfuscate);
            });
        });
    }
    void drawImage(::mce::ClientTexture const& texture,glm::vec2 const& p,glm::vec2 const& size,glm::vec2 const& uv,
                   glm::vec2 const& uvSize,bool const corrected) override {
        if(auto row=find(rect(p,size),Draw::Image)) images.add(*row,Image{&texture,p,size,uv,uvSize,corrected});
        else real.drawImage(texture,p,size,uv,uvSize,corrected);
    }
    void drawNineslice(::mce::ClientTexture const& texture,::NinesliceInfo const& info) override {
        if(auto row=find(rect(info),Draw::Image)) images.add(*row,Slices{&texture,info});
        else real.drawNineslice(texture,info);
    }
    void flushImages(Color const& color,float alpha,::HashedString const& material) override {
        real.flushImages(color,alpha,material);
        images.drain([&](size_t row,auto run){
            posed(row,[&]{
                for(auto& [_,item]:run) {
                    if(auto* i=std::get_if<Image>(&item))
                        real.drawImage(*i->texture,i->position,i->size,i->uv,i->uvSize,i->corrected);
                    else {auto& s=std::get<Slices>(item);real.drawNineslice(*s.texture,s.info);}
                }
                real.flushImages(color,alpha,material);
            });
        });
    }
    void drawRectangle(Area const& a,Color const& color,float alpha,int thickness) override {
        if(auto row=find(rect(a),Draw::Image)) posed(*row,[&]{real.drawRectangle(a,color,alpha,thickness);});
        else real.drawRectangle(a,color,alpha,thickness);
    }
    void fillRectangle(Area const& a,Color const& color,float alpha) override {
        if(auto row=find(rect(a),Draw::Image)) posed(*row,[&]{real.fillRectangle(a,color,alpha);});
        else real.fillRectangle(a,color,alpha);
    }
    // Cached meshes only hold custom renderers. Those rows are never selected.
    void beginSharedMeshBatch(::ComponentRenderBatch& b) override {++shared;real.beginSharedMeshBatch(b);}
    void endSharedMeshBatch(::ComponentRenderBatch& b) override {real.endSharedMeshBatch(b);if(shared) --shared;}

    int getLineLength(::Font& f,std::string const& s,float size,bool symbol) const override {return real.getLineLength(f,s,size,symbol);}
    float getTextAlpha() const override {return real.getTextAlpha();}
    void setTextAlpha(float alpha) override {real.setTextAlpha(alpha);}
    void reserveSharedMeshBatch(uint64 n) override {real.reserveSharedMeshBatch(n);}
    uint64 getSharedMeshBatchVertexCount() const override {return real.getSharedMeshBatchVertexCount();}
    void increaseStencilRef() override {real.increaseStencilRef();}
    void decreaseStencilRef() override {real.decreaseStencilRef();}
    void resetStencilRef() override {real.resetStencilRef();}
    void fillRectangleStencil(Area const& a) override {real.fillRectangleStencil(a);}
    void enableScissorTest(Area const& a) override {real.enableScissorTest(a);}
    void disableScissorTest() override {real.disableScissorTest();}
    void setClippingRectangle(Area const& a) override {real.setClippingRectangle(a);}
    void setFullClippingRectangle() override {real.setFullClippingRectangle();}
    void saveCurrentClippingRectangle() override {real.saveCurrentClippingRectangle();}
    void restoreSavedClippingRectangle() override {real.restoreSavedClippingRectangle();}
    Area getFullClippingRectangle() const override {return real.getFullClippingRectangle();}
    bool updateCustom(::gsl::not_null<::CustomRenderComponent*> c) override {return real.updateCustom(c);}
    void renderCustom(::gsl::not_null<::CustomRenderComponent*> c,int pass) override {real.renderCustom(c,pass);}
    void cleanup() override {real.cleanup();}
    void removePersistentMeshes() override {real.removePersistentMeshes();}
    ::mce::TexturePtr getTexture(::ResourceLocation const& r,bool reload) const override {return real.getTexture(r,reload);}
    ::mce::TexturePtr getZippedTexture(::Core::Path const& zip,::ResourceLocation const& r,bool reload) const override {return real.getZippedTexture(zip,r,reload);}
    bool unloadTexture(::ResourceLocation const& r) override {return real.unloadTexture(r);}
    ::UITextureInfoPtr getUITextureInfo(::ResourceLocation const& r,bool reload) const override {return real.getUITextureInfo(r,reload);}
    void touchTexture(::ResourceLocation const& r) override {real.touchTexture(r);}
    ::UIMeasureStrategy& getMeasureStrategy() override {return real.getMeasureStrategy();}
    void snapImageSizeToGrid(glm::vec2& v) const override {real.snapImageSizeToGrid(v);}
    void snapImagePositionToGrid(glm::vec2& v) const override {real.snapImagePositionToGrid(v);}
    void notifyImageEstimate(uint64 n) override {real.notifyImageEstimate(n);}
};
}
