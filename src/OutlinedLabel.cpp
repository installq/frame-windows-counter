#include "OutlinedLabel.hpp"
#include <array>
using namespace geode::prelude;
namespace fwc {
OutlinedLabel* OutlinedLabel::create(std::string const& text){
    auto* node=new OutlinedLabel;
    if(node->init(text)){node->autorelease();return node;}
    delete node;return nullptr;
}
bool OutlinedLabel::init(std::string const& text){
    if(!CCNodeRGBA::init())return false;
    m_text=CCLabelBMFont::create(text.c_str(),"bigFont.fnt");
    if(!m_text)return false;
    m_text->setAnchorPoint({0,0});
    m_outline=CCSpriteBatchNode::createWithTexture(m_text->getTexture());
    if(!m_outline)return false;
    addChild(m_outline,0);addChild(m_text,1);
    setContentSize(m_text->getContentSize());rebuildOutline();return true;
}
void OutlinedLabel::setString(std::string const& text){
    if(!m_text||text==m_text->getString())return;
    m_text->setString(text.c_str());setContentSize(m_text->getContentSize());
    rebuildOutline();
}
void OutlinedLabel::rebuildOutline(){
    m_outline->removeAllChildrenWithCleanup(true);
    if(!m_text->getChildren())return;
    constexpr float edge=2.f;
    std::array<CCPoint,8> offsets{{{-edge,0},{edge,0},{0,-edge},{0,edge},
        {-edge,-edge},{-edge,edge},{edge,-edge},{edge,edge}}};
    for(auto* object:CCArrayExt<CCObject*>(m_text->getChildren())){
        auto* glyph=typeinfo_cast<CCSprite*>(object);
        if(!glyph||!glyph->isVisible())continue;
        for(auto offset:offsets){
            auto* copy=CCSprite::createWithTexture(m_text->getTexture(),glyph->getTextureRect());
            copy->setTextureRect(glyph->getTextureRect(),glyph->isTextureRectRotated(),glyph->getContentSize());
            copy->setAnchorPoint(glyph->getAnchorPoint());copy->setPosition(glyph->getPosition()+offset);
            copy->setScaleX(glyph->getScaleX());copy->setScaleY(glyph->getScaleY());
            copy->setRotationX(glyph->getRotationX());copy->setRotationY(glyph->getRotationY());
            copy->setFlipX(glyph->isFlipX());copy->setFlipY(glyph->isFlipY());
            copy->setColor({0,0,0});copy->setOpacity(getOpacity());m_outline->addChild(copy);
        }
    }
}
void OutlinedLabel::setColor(ccColor3B const& color){
    CCNodeRGBA::setColor(color);if(m_text)m_text->setColor(color);
}
void OutlinedLabel::setOpacity(GLubyte opacity){
    CCNodeRGBA::setOpacity(opacity);if(m_text)m_text->setOpacity(opacity);
    if(m_outline&&m_outline->getChildren())for(auto* sprite:CCArrayExt<CCSprite*>(m_outline->getChildren()))sprite->setOpacity(opacity);
}
}
