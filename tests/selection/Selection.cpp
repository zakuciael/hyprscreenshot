#include "capture/ActiveWindow.hpp"
#include "selection/Selection.hpp"

#include <hyprtoolkit/window/Window.hpp>

#include <gtest/gtest.h>

using namespace Hyprtoolkit;
using namespace Hyprutils::Math;

static const CBox LEFT_SCREEN  = {0, 100, 1920, 1080};
static const CBox RIGHT_SCREEN = {1920, -200, 1280, 2000};

class CSelectionTest : public testing::Test {
  protected:
    void SetUp() override {
        m_selection.setScreens({LEFT_SCREEN, RIGHT_SCREEN});
    }

    void drag(const Vector2D& from, const Vector2D& to, bool constrained = false) {
        m_selection.press(from);
        m_selection.move(to, constrained);
        m_selection.release();
    }

    void expectBox(const CBox& box) {
        ASSERT_TRUE(m_selection.box());

        const auto& BOX = *m_selection.box();
        EXPECT_EQ(BOX, box) << BOX.x << " " << BOX.y << " " << BOX.w << " " << BOX.h;
    }

    CSelection m_selection;
};

TEST_F(CSelectionTest, clickSelectsTheScreen) {
    EXPECT_FALSE(m_selection.box());

    drag({500, 500}, {502, 502});
    expectBox(LEFT_SCREEN);

    drag({1920, 500}, {1920, 500});
    expectBox(RIGHT_SCREEN);
}

TEST_F(CSelectionTest, movingWithoutAPressDoesNothing) {
    m_selection.move({500, 500});
    m_selection.release();

    EXPECT_FALSE(m_selection.box());
}

TEST_F(CSelectionTest, dragSelectsAnyDirection) {
    drag({100, 200}, {300, 500});
    expectBox({100, 200, 200, 300});

    drag({900, 900}, {700, 800});
    expectBox({700, 800, 200, 100});
}

TEST_F(CSelectionTest, dragSpansScreens) {
    drag({1800, 300}, {2000, 400});
    expectBox({1800, 300, 200, 100});
}

TEST_F(CSelectionTest, dragIsClampedToTheLayout) {
    drag({3000, 1000}, {9000, 9000});
    expectBox({3000, 1000, 200, 800});

    drag({100, 300}, {-9000, -9000});
    expectBox({0, -200, 100, 500});
}

TEST_F(CSelectionTest, boxIsNeverEmpty) {
    drag({100, 200}, {300, 200});
    expectBox({100, 200, 200, 1});

    // has to stay in the layout, too
    drag({3200, 300}, {3200, 400});
    expectBox({3199, 300, 1, 100});
}

TEST_F(CSelectionTest, draggingOnlyPastTheThreshold) {
    m_selection.press({100, 200});
    EXPECT_FALSE(m_selection.dragging());

    m_selection.move({102, 200});
    EXPECT_FALSE(m_selection.dragging());

    m_selection.move({110, 210});
    EXPECT_TRUE(m_selection.dragging());

    // coming back doesn't make it a click
    m_selection.move({101, 201});
    EXPECT_TRUE(m_selection.dragging());

    m_selection.release();
    EXPECT_FALSE(m_selection.dragging());
    expectBox({100, 200, 1, 1});
}

TEST_F(CSelectionTest, newScreensClearTheSelection) {
    m_selection.press({100, 200});
    m_selection.move({300, 500});
    m_selection.setScreens({LEFT_SCREEN});

    EXPECT_FALSE(m_selection.dragging());
    EXPECT_FALSE(m_selection.box());
}

TEST_F(CSelectionTest, edgesAt) {
    EXPECT_EQ(m_selection.edgesAt({100, 200}), HT_RESIZE_EDGE_NONE);

    drag({100, 200}, {300, 500});

    EXPECT_EQ(m_selection.edgesAt({100, 200}), HT_RESIZE_EDGE_TOP_LEFT);
    EXPECT_EQ(m_selection.edgesAt({305, 195}), HT_RESIZE_EDGE_TOP_RIGHT);
    EXPECT_EQ(m_selection.edgesAt({95, 495}), HT_RESIZE_EDGE_BOTTOM_LEFT);
    EXPECT_EQ(m_selection.edgesAt({300, 500}), HT_RESIZE_EDGE_BOTTOM_RIGHT);
    EXPECT_EQ(m_selection.edgesAt({200, 205}), HT_RESIZE_EDGE_TOP);
    EXPECT_EQ(m_selection.edgesAt({200, 495}), HT_RESIZE_EDGE_BOTTOM);
    EXPECT_EQ(m_selection.edgesAt({95, 350}), HT_RESIZE_EDGE_LEFT);
    EXPECT_EQ(m_selection.edgesAt({305, 350}), HT_RESIZE_EDGE_RIGHT);
    EXPECT_EQ(m_selection.edgesAt({200, 350}), HT_RESIZE_EDGE_NONE);

    // in line with the edges, but not on them
    EXPECT_EQ(m_selection.edgesAt({100, 800}), HT_RESIZE_EDGE_NONE);
    EXPECT_EQ(m_selection.edgesAt({800, 200}), HT_RESIZE_EDGE_NONE);
}

TEST_F(CSelectionTest, tinyBoxHasBothEdges) {
    drag({100, 200}, {106, 206});

    EXPECT_EQ(m_selection.edgesAt({101, 201}), HT_RESIZE_EDGE_TOP_LEFT);
    EXPECT_EQ(m_selection.edgesAt({105, 205}), HT_RESIZE_EDGE_BOTTOM_RIGHT);
}

TEST_F(CSelectionTest, wholeScreenCantBeResized) {
    drag({500, 500}, {500, 500});
    EXPECT_EQ(m_selection.edgesAt({1, 500}), HT_RESIZE_EDGE_NONE);

    drag({2, 500}, {50, 550});
    expectBox({2, 500, 48, 50});
}

TEST_F(CSelectionTest, resizeEdge) {
    drag({100, 200}, {300, 500});

    // keeps the distance to the cursor, and ignores the other axis
    drag({303, 350}, {403, 900});
    expectBox({100, 200, 300, 300});

    drag({200, 198}, {900, 248});
    expectBox({100, 250, 300, 250});
}

TEST_F(CSelectionTest, resizeCorner) {
    drag({100, 200}, {300, 500});

    drag({300, 500}, {2000, 600});
    expectBox({100, 200, 1900, 400});

    drag({100, 200}, {150, 100});
    expectBox({150, 100, 1850, 500});
}

TEST_F(CSelectionTest, resizePastTheOtherEdgeFlips) {
    drag({100, 200}, {300, 500});

    drag({100, 350}, {400, 350});
    expectBox({300, 200, 100, 300});
}

TEST_F(CSelectionTest, clickOnAnEdgeDoesNothing) {
    drag({100, 200}, {300, 500});

    drag({303, 350}, {303, 350});
    expectBox({100, 200, 200, 300});
}

TEST_F(CSelectionTest, moveBox) {
    drag({100, 200}, {300, 500});
    EXPECT_TRUE(m_selection.movableAt({200, 350}));
    EXPECT_FALSE(m_selection.movableAt({300, 500}));
    EXPECT_FALSE(m_selection.movableAt({400, 350}));

    drag({200, 350}, {1950, 400});
    expectBox({1850, 250, 200, 300});

    drag({1900, 400}, {9000, -9000});
    expectBox({3000, -200, 200, 300});
}

TEST_F(CSelectionTest, clickInsideDoesNothing) {
    drag({100, 200}, {300, 500});

    drag({200, 350}, {200, 350});
    expectBox({100, 200, 200, 300});
}

TEST_F(CSelectionTest, wholeScreenCantBeMoved) {
    drag({500, 500}, {500, 500});
    EXPECT_FALSE(m_selection.movableAt({500, 500}));

    drag({500, 500}, {600, 700});
    expectBox({500, 500, 100, 200});
}

TEST_F(CSelectionTest, carryANewBox) {
    m_selection.press({100, 200});
    m_selection.move({300, 500});

    m_selection.setCarried(true);
    expectBox({100, 200, 200, 300});

    m_selection.move({350, 600});
    expectBox({150, 300, 200, 300});
    EXPECT_TRUE(m_selection.dragging());

    // goes on from there
    m_selection.setCarried(false);
    expectBox({150, 300, 200, 300});

    m_selection.move({400, 700});
    expectBox({150, 300, 250, 400});

    // past the corner that moved
    m_selection.move({100, 250});
    expectBox({100, 250, 50, 50});
}

TEST_F(CSelectionTest, carryAnEdge) {
    drag({100, 200}, {300, 500});

    m_selection.press({303, 350});
    m_selection.move({403, 350});
    m_selection.setCarried(true);
    m_selection.move({413, 370});
    expectBox({110, 220, 300, 300});

    m_selection.setCarried(false);
    m_selection.move({423, 900});
    expectBox({110, 220, 310, 300});
}

TEST_F(CSelectionTest, carryingStaysInTheLayout) {
    m_selection.press({100, 200});
    m_selection.move({300, 500});
    m_selection.setCarried(true);

    m_selection.move({0, 500});
    expectBox({0, 200, 200, 300});

    // the corner is still as far from the cursor
    m_selection.setCarried(false);
    m_selection.move({10, 510});
    expectBox({0, 200, 210, 310});
}

TEST_F(CSelectionTest, carryingEndsWithTheDrag) {
    m_selection.press({100, 200});
    m_selection.move({300, 500});
    m_selection.setCarried(true);
    m_selection.release();
    expectBox({100, 200, 200, 300});

    drag({800, 800}, {900, 900});
    expectBox({800, 800, 100, 100});

    m_selection.press({1000, 800});
    m_selection.move({1100, 900});
    m_selection.setCarried(true);
    m_selection.move({1200, 900});
    EXPECT_TRUE(m_selection.cancel());
    expectBox({800, 800, 100, 100});
}

TEST_F(CSelectionTest, carryingIsIgnoredWithoutResizing) {
    m_selection.setCarried(true);
    drag({100, 200}, {300, 500});
    expectBox({100, 200, 200, 300});

    m_selection.press({200, 350});
    m_selection.move({250, 350});
    m_selection.setCarried(true);
    m_selection.setCarried(false);
    m_selection.move({300, 350});
    expectBox({200, 200, 200, 300});
}

TEST_F(CSelectionTest, constrainedIsASquare) {
    drag({100, 200}, {300, 250}, true);
    expectBox({100, 200, 200, 200});

    drag({900, 900}, {850, 600}, true);
    expectBox({600, 600, 300, 300});

    // corners
    drag({600, 600}, {500, 700}, true);
    expectBox({500, 500, 400, 400});
}

TEST_F(CSelectionTest, constrainedStaysInTheLayout) {
    drag({3000, 1000}, {3150, 1700}, true);
    expectBox({3000, 1000, 200, 200});

    drag({100, 300}, {50, -9000}, true);
    expectBox({0, 200, 100, 100});
}

TEST_F(CSelectionTest, edgesAreNotConstrained) {
    drag({100, 200}, {300, 500});

    drag({300, 350}, {400, 350}, true);
    expectBox({100, 200, 300, 300});

    drag({200, 500}, {200, 700}, true);
    expectBox({100, 200, 300, 500});
}

TEST_F(CSelectionTest, cancelPutsBackThePreviousOne) {
    const auto CANCEL_DRAG = [this](const Vector2D& from, const Vector2D& to) {
        m_selection.press(from);
        m_selection.move(to);
        EXPECT_TRUE(m_selection.cancel());
        EXPECT_FALSE(m_selection.dragging());

        // still pressed
        m_selection.move({700, 700});
        m_selection.release();
    };

    // a new one, with nothing before
    CANCEL_DRAG({100, 200}, {300, 500});
    EXPECT_FALSE(m_selection.box());

    drag({100, 200}, {300, 500});

    // a new one, resizing, moving, and something that could be a click
    CANCEL_DRAG({800, 800}, {900, 900});
    expectBox({100, 200, 200, 300});
    CANCEL_DRAG({300, 500}, {900, 900});
    expectBox({100, 200, 200, 300});
    CANCEL_DRAG({200, 350}, {900, 900});
    expectBox({100, 200, 200, 300});
    CANCEL_DRAG({800, 800}, {800, 800});
    expectBox({100, 200, 200, 300});
}

TEST_F(CSelectionTest, cancelWithoutADragDoesNothing) {
    drag({100, 200}, {300, 500});

    EXPECT_FALSE(m_selection.cancel());
    expectBox({100, 200, 200, 300});
}

TEST_F(CSelectionTest, clear) {
    drag({100, 200}, {300, 500});

    m_selection.clear();
    EXPECT_FALSE(m_selection.box());
    EXPECT_FALSE(m_selection.dragging());
}

TEST_F(CSelectionTest, selectScreen) {
    m_selection.selectScreen({500, 500});
    expectBox(LEFT_SCREEN);

    // prefers the cursor
    m_selection.move({2000, 500});
    m_selection.selectScreen({500, 500});
    expectBox(RIGHT_SCREEN);

    // which might be on a screen that's gone
    m_selection.setScreens({LEFT_SCREEN});
    m_selection.selectScreen({500, 500});
    expectBox(LEFT_SCREEN);
}

TEST_F(CSelectionTest, selectScreenIsIgnoredWhileDragging) {
    m_selection.press({100, 200});
    m_selection.selectScreen({500, 500});
    EXPECT_FALSE(m_selection.box());

    m_selection.move({300, 500});
    m_selection.selectScreen({500, 500});
    expectBox({100, 200, 200, 300});
}

TEST_F(CSelectionTest, clickSelectsAWindow) {
    const CBox WINDOW       = {200, 200, 400, 300};
    const CBox SMALLER      = {250, 250, 80, 80};
    const CBox OTHER_SCREEN = {2000, 0, 200, 200};

    m_selection.setWindows({WINDOW, SMALLER, OTHER_SCREEN});

    drag({300, 300}, {300, 300});
    expectBox(SMALLER);

    drag({220, 220}, {220, 220});
    expectBox(WINDOW);

    // empty space is still the screen
    drag({50, 150}, {50, 150});
    expectBox(LEFT_SCREEN);
}

TEST_F(CSelectionTest, clickSelectsMaximizedWindowOverCoveredTile) {
    m_selection.setWindows(Windows::parseClients(R"([
        { "at": [960, 140], "size": [940, 1000], "mapped": true, "hidden": false, "visible": false },
        { "at": [20, 140], "size": [1880, 1000], "visible": true, "fullscreen": 1 }
    ])"));

    drag({1400, 500}, {1400, 500});
    expectBox({20, 140, 1880, 1000});
}

TEST_F(CSelectionTest, clickClipsAWindowToTheLayout) {
    m_selection.setWindows({{3100, 1700, 200, 200}});

    drag({3150, 1750}, {3150, 1750});
    expectBox({3100, 1700, 100, 100});
}

TEST_F(CSelectionTest, dragDoesNotSnapToAWindow) {
    m_selection.setWindows({{100, 200, 800, 600}});

    drag({150, 250}, {300, 400});
    expectBox({150, 250, 150, 150});
}

TEST_F(CSelectionTest, newScreensClearTheWindows) {
    m_selection.setWindows({{100, 200, 50, 50}});
    m_selection.setScreens({LEFT_SCREEN});

    EXPECT_TRUE(m_selection.windows().empty());

    drag({120, 220}, {120, 220});
    expectBox(LEFT_SCREEN);
}

TEST_F(CSelectionTest, select) {
    m_selection.select({1800, 300, 200, 100});
    expectBox({1800, 300, 200, 100});

    m_selection.select({-100, -9000, 1e6, 1e6});
    expectBox({0, -200, 3200, 2000});

    m_selection.select({3200, 0, 100, 100});
    EXPECT_FALSE(m_selection.box());

    m_selection.press({100, 200});
    m_selection.move({300, 500});
    m_selection.select({500, 500, 50, 50});
    EXPECT_FALSE(m_selection.dragging());
    expectBox({500, 500, 50, 50});
}

TEST_F(CSelectionTest, adjust) {
    // nothing to adjust
    m_selection.adjust({100, 200, 50, 50});
    EXPECT_FALSE(m_selection.box());

    drag({100, 200}, {300, 500});
    m_selection.adjust({101.5, 200, 199, 301});
    expectBox({101.5, 200, 199, 301});

    // up to the edges of the layout
    m_selection.adjust({0, -200, 3200, 1});
    expectBox({0, -200, 3200, 1});

    for (const auto& b : std::vector<CBox>{{-1, 0, 50, 50}, {0, -201, 50, 50}, {3151, 0, 50, 50}, {0, 1751, 50, 50}, {0, 0, 0.5, 50}, {0, 0, 50, 0}, {0, 0, -50, 50}}) {
        m_selection.adjust(b);
        expectBox({0, -200, 3200, 1});
    }
}

TEST_F(CSelectionTest, adjustIsIgnoredWhenItCantBeChanged) {
    drag({500, 500}, {500, 500});
    m_selection.adjust({100, 200, 50, 50});
    expectBox(LEFT_SCREEN);

    m_selection.press({100, 200});
    m_selection.move({300, 500});
    m_selection.adjust({100, 200, 50, 50});
    expectBox({100, 200, 200, 300});
}
