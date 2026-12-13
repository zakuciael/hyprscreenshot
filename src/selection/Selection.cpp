#include "Selection.hpp"

#include "../helpers/Bounds.hpp"

#include <algorithm>
#include <cmath>

#include <hyprutils/memory/Casts.hpp>

#include <hyprtoolkit/window/Window.hpp>

using namespace Hyprtoolkit;
using namespace Hyprutils::Math;
using namespace Hyprutils::Memory;

constexpr double DRAG_THRESHOLD = 5;
constexpr double MIN_SIZE       = 1;
constexpr double HANDLE_SIZE    = 8;

void             CSelection::setScreens(std::vector<CBox>&& screens) {
    m_screens = std::move(screens);
    m_windows.clear();
    m_bounds = boundsOf(m_screens);
    m_cursor.reset();

    clear();
}

void CSelection::setWindows(std::vector<CBox>&& windows) {
    m_windows = std::move(windows);
}

const std::vector<CBox>& CSelection::screens() const {
    return m_screens;
}

const std::vector<CBox>& CSelection::windows() const {
    return m_windows;
}

const std::optional<CBox>& CSelection::box() const {
    return m_box;
}

bool CSelection::dragging() const {
    return m_drag.mode != DRAG_NONE && m_drag.mode != DRAG_PENDING;
}

static uint32_t edgeNear(double pos, double start, double end, eResizeEdge startEdge, eResizeEdge endEdge) {
    const auto TO_START = std::abs(pos - start);
    const auto TO_END   = std::abs(pos - end);

    if (std::min(TO_START, TO_END) > HANDLE_SIZE)
        return HT_RESIZE_EDGE_NONE;

    return TO_START < TO_END ? startEdge : endEdge;
}

eResizeEdge CSelection::edgesAt(const Vector2D& pos) const {
    if (!m_box || wholeScreen() || !m_box->copy().expand(HANDLE_SIZE).containsPoint(pos))
        return HT_RESIZE_EDGE_NONE;

    const auto END = m_box->extent();

    return sc<eResizeEdge>(edgeNear(pos.x, m_box->x, END.x, HT_RESIZE_EDGE_LEFT, HT_RESIZE_EDGE_RIGHT) |
                           edgeNear(pos.y, m_box->y, END.y, HT_RESIZE_EDGE_TOP, HT_RESIZE_EDGE_BOTTOM));
}

bool CSelection::movableAt(const Vector2D& pos) const {
    return m_box && !wholeScreen() && edgesAt(pos) == HT_RESIZE_EDGE_NONE && m_box->containsPoint(pos);
}

// these can't be changed, otherwise there would be no space left to start a new box from
bool CSelection::wholeScreen() const {
    return m_box && std::ranges::contains(m_screens, *m_box);
}

void CSelection::press(const Vector2D& pos) {
    if (const auto EDGES = edgesAt(pos); EDGES != HT_RESIZE_EDGE_NONE) {
        startResize(pos, EDGES);
        m_events.changed.emit();
        return;
    }

    if (movableAt(pos)) {
        m_drag = {.mode = DRAG_MOVE, .start = pos, .offset = m_box->pos() - pos, .previous = m_box};
        m_events.changed.emit();
        return;
    }

    m_drag = {.mode = DRAG_PENDING, .start = pos, .anchor = pos, .previous = m_box};
}

void CSelection::move(const Vector2D& pos, bool constrained) {
    m_cursor = pos;

    if (m_drag.mode == DRAG_PENDING && m_drag.start.distance(pos) >= DRAG_THRESHOLD)
        m_drag.mode = DRAG_RESIZE;

    if (!dragging())
        return;

    if (m_drag.mode == DRAG_MOVE)
        moveTo(pos);
    else
        resizeTo(pos, constrained);

    m_events.changed.emit();
}

void CSelection::setCarried(bool carried) {
    if (m_drag.carried == carried || !m_box || !m_cursor)
        return;

    if (carried && m_drag.mode != DRAG_RESIZE)
        return;

    // both corners move with the box
    if (carried) {
        m_drag.carriedAnchor  = m_drag.anchor - m_box->pos();
        m_drag.carriedGrabbed = *m_cursor + m_drag.offset - m_box->pos();
        m_drag.offset         = m_box->pos() - *m_cursor;
    } else {
        m_drag.anchor = m_box->pos() + m_drag.carriedAnchor;
        m_drag.offset = m_box->pos() + m_drag.carriedGrabbed - *m_cursor;
    }

    m_drag.mode    = carried ? DRAG_MOVE : DRAG_RESIZE;
    m_drag.carried = carried;
}

void CSelection::release() {
    if (m_drag.mode == DRAG_NONE)
        return;

    if (m_drag.mode == DRAG_PENDING)
        selectScreenAt(m_drag.start);

    m_drag = {};

    m_events.changed.emit();
}

bool CSelection::cancel() {
    if (m_drag.mode == DRAG_NONE)
        return false;

    m_box  = m_drag.previous;
    m_drag = {};

    m_events.changed.emit();
    return true;
}

void CSelection::clear() {
    m_box.reset();
    m_drag = {};

    m_events.changed.emit();
}

void CSelection::selectScreen(const Vector2D& fallback) {
    if (m_drag.mode != DRAG_NONE)
        return;

    selectScreenAt(m_cursor.value_or(fallback));

    m_events.changed.emit();
}

void CSelection::select(const CBox& box) {
    m_box.reset();
    m_drag = {};

    if (const auto VISIBLE = box.intersection(m_bounds); !VISIBLE.empty())
        m_box = VISIBLE;

    m_events.changed.emit();
}

void CSelection::adjust(const CBox& box) {
    // these are the result of scaling back and forth
    constexpr double TOLERANCE = 0.001;

    if (!m_box || wholeScreen() || m_drag.mode != DRAG_NONE)
        return;

    const auto ALLOWED = m_bounds.copy().expand(TOLERANCE);
    const auto END     = box.extent();
    const auto MAX     = ALLOWED.extent();

    if (box.x < ALLOWED.x || box.y < ALLOWED.y || END.x > MAX.x || END.y > MAX.y)
        return;

    if (box.w < MIN_SIZE - TOLERANCE || box.h < MIN_SIZE - TOLERANCE)
        return;

    m_box = box;

    m_events.changed.emit();
}

void CSelection::startResize(const Vector2D& pos, eResizeEdge edges) {
    const auto     START = m_box->pos();
    const auto     END   = m_box->extent();
    const bool     LEFT  = edges & HT_RESIZE_EDGE_LEFT;
    const bool     TOP   = edges & HT_RESIZE_EDGE_TOP;

    const Vector2D GRABBED = {LEFT ? START.x : END.x, TOP ? START.y : END.y};

    m_drag = {
        .mode       = DRAG_RESIZE,
        .start      = pos,
        .anchor     = {LEFT ? END.x : START.x, TOP ? END.y : START.y},
        .offset     = GRABBED - pos,
        .horizontal = LEFT || (edges & HT_RESIZE_EDGE_RIGHT),
        .vertical   = TOP || (edges & HT_RESIZE_EDGE_BOTTOM),
        .previous   = m_box,
    };
}

// dragging past the anchor flips the box
static void resizeAxis(double& pos, double& size, double anchor, double to, double min, double max) {
    to   = std::clamp(to, min, max);
    size = std::max(std::abs(to - anchor), MIN_SIZE);
    pos  = std::min({anchor, to, max - size});
}

void CSelection::resizeTo(const Vector2D& pos, bool constrained) {
    const auto MAX = m_bounds.extent();
    CBox       box = m_box.value_or({});
    auto       to  = pos + m_drag.offset;

    // an edge has no other side to be as long as
    if (constrained && m_drag.horizontal && m_drag.vertical)
        to = constrain(to);

    if (m_drag.horizontal)
        resizeAxis(box.x, box.w, m_drag.anchor.x, to.x, m_bounds.x, MAX.x);

    if (m_drag.vertical)
        resizeAxis(box.y, box.h, m_drag.anchor.y, to.y, m_bounds.y, MAX.y);

    m_box = box;
}

// a corner that makes it a square, which has to fit
Vector2D CSelection::constrain(const Vector2D& corner) const {
    const auto   DELTA = corner - m_drag.anchor;
    const auto   MAX   = m_bounds.extent();

    const double SPACE_X = DELTA.x < 0 ? m_drag.anchor.x - m_bounds.x : MAX.x - m_drag.anchor.x;
    const double SPACE_Y = DELTA.y < 0 ? m_drag.anchor.y - m_bounds.y : MAX.y - m_drag.anchor.y;
    const double SIDE    = std::min({std::max(std::abs(DELTA.x), std::abs(DELTA.y)), SPACE_X, SPACE_Y});

    return m_drag.anchor + Vector2D{std::copysign(SIDE, DELTA.x), std::copysign(SIDE, DELTA.y)};
}

void CSelection::moveTo(const Vector2D& pos) {
    const auto TO  = pos + m_drag.offset;
    const auto MAX = m_bounds.extent() - m_box->size();

    m_box->x = std::clamp(TO.x, m_bounds.x, MAX.x);
    m_box->y = std::clamp(TO.y, m_bounds.y, MAX.y);
}

std::optional<CBox> CSelection::windowAt(const Vector2D& pos) const {
    std::optional<CBox> best;

    for (const auto& w : m_windows) {
        if (!w.containsPoint(pos))
            continue;

        if (!best || w.w * w.h < best->w * best->h)
            best = w;
    }

    return best;
}

void CSelection::selectScreenAt(const Vector2D& pos) {
    if (const auto WINDOW = windowAt(pos)) {
        if (const auto VISIBLE = WINDOW->intersection(m_bounds); !VISIBLE.empty()) {
            m_box = VISIBLE;
            return;
        }
    }

    const auto IT = std::ranges::find_if(m_screens, [&pos](const auto& s) { return s.containsPoint(pos); });
    if (IT != m_screens.end())
        m_box = *IT;
}
