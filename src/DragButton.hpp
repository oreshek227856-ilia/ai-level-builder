#pragma once
// A button you can drag around the editor. A short tap presses it, dragging moves it.
// The position is saved, so it stays where you put it next time.
#include <Geode/Geode.hpp>

#include <algorithm>
#include <functional>

using namespace geode::prelude;

class DragButton : public CCLayer {
protected:
    CCNode* m_visual = nullptr;
    std::function<void()> m_onTap;
    CCPoint m_touchStart = {0.f, 0.f};
    CCPoint m_grab = {0.f, 0.f};
    float m_baseScale = 1.f;
    bool m_down = false;
    bool m_dragging = false;

    static CCPoint clampToScreen(CCPoint p) {
        auto win = CCDirector::get()->getWinSize();
        p.x = std::max(30.f, std::min(win.width - 30.f, p.x));
        p.y = std::max(30.f, std::min(win.height - 30.f, p.y));
        return p;
    }

    bool init(CCNode* visual, CCPoint pos, std::function<void()> onTap) {
        if (!CCLayer::init()) return false;
        m_visual = visual;
        m_onTap = std::move(onTap);
        m_baseScale = visual->getScale();
        visual->setPosition(clampToScreen(pos));
        this->addChild(visual);
        this->setTouchEnabled(true);
        return true;
    }

public:
    static DragButton* create(CCNode* visual, CCPoint pos, std::function<void()> onTap) {
        auto ret = new DragButton();
        if (ret && ret->init(visual, pos, std::move(onTap))) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }

    void registerWithTouchDispatcher() override {
        // negative number = we get touches before the editor's own buttons
        CCDirector::get()->getTouchDispatcher()->addTargetedDelegate(this, -600, true);
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!this->isVisible()) return false;
        auto p = this->convertTouchToNodeSpace(touch);
        if (!m_visual->boundingBox().containsPoint(p)) return false;
        m_down = true;
        m_dragging = false;
        m_touchStart = p;
        m_grab = m_visual->getPosition() - p;
        m_visual->setScale(m_baseScale * 1.1f);
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (!m_down) return;
        auto p = this->convertTouchToNodeSpace(touch);
        if (!m_dragging && ccpDistance(p, m_touchStart) > 10.f) m_dragging = true;
        if (m_dragging) m_visual->setPosition(clampToScreen(p + m_grab));
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (!m_down) return;
        m_down = false;
        m_visual->setScale(m_baseScale);
        if (m_dragging) {
            auto pos = m_visual->getPosition();
            Mod::get()->setSavedValue<float>("ai-btn-x", pos.x);
            Mod::get()->setSavedValue<float>("ai-btn-y", pos.y);
        } else if (m_onTap) {
            m_onTap();
        }
        m_dragging = false;
    }

    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_down = false;
        m_dragging = false;
        if (m_visual) m_visual->setScale(m_baseScale);
    }
};