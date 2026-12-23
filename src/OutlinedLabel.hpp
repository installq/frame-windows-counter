#pragma once
#include <Geode/Geode.hpp>
#include <string>

namespace fwc {
// Two batches per label: original colored glyphs and a shared black-outline
// batch. Avoid eight complete font nodes/draw calls for every marker.
class OutlinedLabel : public cocos2d::CCNodeRGBA {
    cocos2d::CCLabelBMFont* m_text=nullptr;
    cocos2d::CCSpriteBatchNode* m_outline=nullptr;
    bool init(std::string const&);
    void rebuildOutline();
public:
    static OutlinedLabel* create(std::string const&);
    void setString(std::string const&);
    void setColor(cocos2d::ccColor3B const&) override;
    void setOpacity(GLubyte) override;
};
}
