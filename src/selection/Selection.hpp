#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include <hyprutils/math/Box.hpp>
#include <hyprutils/math/Vector2D.hpp>
#include <hyprutils/signal/Signal.hpp>

namespace Hyprtoolkit {
    enum eResizeEdge : uint32_t;
}

// what's selected, in the layout of all outputs. Can span more than one.
class CSelection {
  public:
    CSelection()  = default;
    ~CSelection() = default;

    // clears the selection
    void setScreens(std::vector<Hyprutils::Math::CBox>&& screens);

    // for snapping a click to a window, like a screen
    void                                        setWindows(std::vector<Hyprutils::Math::CBox>&& windows);

    const std::vector<Hyprutils::Math::CBox>&   screens() const;
    const std::vector<Hyprutils::Math::CBox>&   windows() const;
    const std::optional<Hyprutils::Math::CBox>& box() const;
    bool                                        dragging() const;

    // what a press there would resize
    Hyprtoolkit::eResizeEdge edgesAt(const Hyprutils::Math::Vector2D& pos) const;

    // whether a press there would move the selection
    bool movableAt(const Hyprutils::Math::Vector2D& pos) const;

    void press(const Hyprutils::Math::Vector2D& pos);

    // constrained boxes are squares, unless an edge is dragged
    void move(const Hyprutils::Math::Vector2D& pos, bool constrained = false);
    void release();

    // moves the box instead of resizing it, until it's not carried anymore. Ignored if it's not being resized
    void setCarried(bool carried);

    // puts back what was selected before the press. Returns whether there was one
    bool cancel();

    void clear();

    // the one the cursor is on, or the one at the fallback if it didn't move yet. Ignored while dragging
    void selectScreen(const Hyprutils::Math::Vector2D& fallback);

    // cut off at the edges of the layout, and cleared if nothing is left
    void select(const Hyprutils::Math::CBox& box);

    // ignored while dragging, on whole screens, and if it doesn't fit
    void adjust(const Hyprutils::Math::CBox& box);

    struct {
        Hyprutils::Signal::CSignalT<> changed;
    } m_events;

  private:
    enum eDragMode : uint8_t {
        DRAG_NONE = 0,
        // pressed, but it might still be a click
        DRAG_PENDING,
        DRAG_RESIZE,
        DRAG_MOVE,
    };

    void                                 startResize(const Hyprutils::Math::Vector2D& pos, Hyprtoolkit::eResizeEdge edges);
    void                                 moveTo(const Hyprutils::Math::Vector2D& pos);
    bool                                 wholeScreen() const;
    void                                 resizeTo(const Hyprutils::Math::Vector2D& pos, bool constrained);
    Hyprutils::Math::Vector2D            constrain(const Hyprutils::Math::Vector2D& corner) const;
    void                                 selectScreenAt(const Hyprutils::Math::Vector2D& pos);
    std::optional<Hyprutils::Math::CBox> windowAt(const Hyprutils::Math::Vector2D& pos) const;

    std::vector<Hyprutils::Math::CBox>   m_screens;
    std::vector<Hyprutils::Math::CBox>   m_windows;
    Hyprutils::Math::CBox                m_bounds;
    std::optional<Hyprutils::Math::CBox> m_box;

    // where it was last
    std::optional<Hyprutils::Math::Vector2D> m_cursor;

    struct {
        eDragMode                 mode = DRAG_NONE;
        Hyprutils::Math::Vector2D start;

        // the corner that stays where it is
        Hyprutils::Math::Vector2D anchor;

        // from the cursor to what it grabbed
        Hyprutils::Math::Vector2D offset;

        bool                      horizontal = true;
        bool                      vertical   = true;

        // relative to the box, for resizing it further
        bool                      carried = false;
        Hyprutils::Math::Vector2D carriedAnchor;
        Hyprutils::Math::Vector2D carriedGrabbed;

        // what was selected before
        std::optional<Hyprutils::Math::CBox> previous;
    } m_drag;
};
