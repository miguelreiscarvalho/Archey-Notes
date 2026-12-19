#include <gtest/gtest.h>
#include "gui/RadialMenuGeometry.h"
#include "gui/RadialHoverIntent.h"
TEST(RadialMenuGeometry, CornersFitTheExpandedMenu) {
    for(double extent:{340.,600.,1200.})for(double x:{0.,34.,300.,1200.}) {
        double size=std::min(500.,extent-16.);
        double center=xoj::radial::clampCenter(x,extent,size);
        EXPECT_GE(center-size/2,8.);EXPECT_LE(center+size/2,extent-8.);
    }
}
TEST(RadialMenuGeometry, TapAndDragHaveDistinctThresholds) {
    EXPECT_FALSE(xoj::radial::isDrag(4,4));EXPECT_FALSE(xoj::radial::isDrag(7,0));
    EXPECT_TRUE(xoj::radial::isDrag(8,0));EXPECT_TRUE(xoj::radial::isDrag(6,6));
}
TEST(RadialMenuGeometry, AnimationHasStableEndpoints) {
    EXPECT_EQ(xoj::radial::smooth(0),0);EXPECT_EQ(xoj::radial::smooth(1),1);
    EXPECT_EQ(xoj::radial::smooth(-1),0);EXPECT_EQ(xoj::radial::smooth(2),1);
    double previous=0;for(int i=0;i<=100;++i) {double p=xoj::radial::smooth(i/100.);EXPECT_GE(p,previous);previous=p;}
}
TEST(RadialMenuGeometry, OptionsRemainAdjacentInShortFan) {
    for(double radius:{70.,120.,160.,175.})for(size_t count:{size_t(2),size_t(5),size_t(6)}) {
        double previous=xoj::radial::optionAngle(-1.5,0,count,radius);
        for(size_t i=1;i<count;++i) {
            double angle=xoj::radial::optionAngle(-1.5,i,count,radius);
            double distance=2*radius*std::sin((angle-previous)/2);
            EXPECT_NEAR(distance,54,1e-8); // 48 px button + 6 px gap
            previous=angle;
        }
    }
}

namespace {
void iterateFor(guint milliseconds) {
    auto until = g_get_monotonic_time() + milliseconds * 1000;
    while (g_get_monotonic_time() < until) {
        while (g_main_context_iteration(nullptr, false)) {}
        g_usleep(1000);
    }
}
}
TEST(RadialHoverIntent, LeavingBeforeDelayDoesNotOpen) {
    xoj::radial::HoverIntent hover;
    int opened = 0;
    hover.schedule([&] { ++opened; }, 25);
    iterateFor(5);
    hover.cancel();
    iterateFor(30);
    EXPECT_EQ(opened, 0);
}
TEST(RadialHoverIntent, MovingToAnotherOptionOpensOnlyTheLatestOnce) {
    xoj::radial::HoverIntent hover;
    int first = 0, second = 0;
    hover.schedule([&] { ++first; }, 30);
    iterateFor(5);
    hover.schedule([&] { ++second; }, 5);
    iterateFor(40);
    EXPECT_EQ(first, 0);
    EXPECT_EQ(second, 1);
}
TEST(RadialHoverIntent, DestroyingMenuCancelsPendingCallback) {
    int opened = 0;
    {
        xoj::radial::HoverIntent hover;
        hover.schedule([&] { ++opened; }, 5);
    }
    iterateFor(15);
    EXPECT_EQ(opened, 0);
}
TEST(RadialHoverIntent, CallbackCanScheduleNextLayer) {
    xoj::radial::HoverIntent hover;
    int opened = 0;
    hover.schedule([&] { ++opened; hover.schedule([&] { ++opened; }, 3); }, 3);
    // Windows timer resolution and scheduler load can exceed the requested delay.
    auto deadline = g_get_monotonic_time() + 500000;
    while (opened < 2 && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, false);
        g_usleep(1000);
    }
    EXPECT_EQ(opened, 2);
}
