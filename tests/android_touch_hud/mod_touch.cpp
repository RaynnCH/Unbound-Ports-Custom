// Generic mod touch registry + layout: registration validation, dynamic
// style tables (run #10 rule: total for any id), dispatch queue, and
// custom-control geometry. Build:
//   g++ -std=c++20 -DCVAR_PREFIX_SETTING='"gSettings"' -I. -Isoh \
//     tests/android_touch_hud/mod_touch.cpp soh/soh/ModApi/Touch/ModTouch.cpp
#define CVAR_PREFIX_SETTING "gSettings"
#include "soh/ModApi/Touch/ModTouchRegistry.h"
#include "soh/Enhancements/controls/TouchHudLayout.h"
#include <cassert>
#include <cstring>
#include <string>

static int presses = 0, releases = 0;
static void OnPress(void*) { ++presses; }
static void OnRelease(void*) { ++releases; }

int main() {
    using namespace ModTouch;
    // Totality before any registration: no null labels, no throws.
    for (int style : { -1, 0, 1, 2, 3, 4, 7, 99 }) {
        for (int i = 0; i < TouchHud::BindingCount; ++i) {
            assert(BindingLabel(style, i) != nullptr && BindingLabel(style, i)[0] != '\0');
            assert(BindingCvar(style, i) != nullptr);
            int action = DefaultAction(style, i);
            assert(action >= 0 && action < TouchHud::ActionCount);
        }
        assert(JumpCvar(style) != nullptr);
        assert(PlacementKey(style) != nullptr);
    }
    assert(ResolveStyle(99, nullptr) == SOH_TOUCH_STYLE_MAX - 1);
    assert(ResolveStyle(-5, "nope") == 0);

    SOHModTouchActionDef action = { sizeof(SOHModTouchActionDef), "test.open_map", "Open Map",
                                    OnPress, OnRelease, nullptr };
    assert(ModTouch_RegisterAction(&action));
    assert(!ModTouch_RegisterAction(&action)); // duplicate refused
    SOHModTouchActionDef badAction = action;
    badAction.key = "Bad Key!";
    assert(!ModTouch_RegisterAction(&badAction));

    static const SOHModTouchControl controls[] = {
        { "a", "A", SOH_TOUCH_ACTION_A, nullptr, 99, 101, 74, 74, -1, -1, 0x22707b,
          SOH_TOUCH_ANCHOR_RIGHT | SOH_TOUCH_ANCHOR_BOTTOM },
        { "cd", "Y", SOH_TOUCH_ACTION_MANUAL_JUMP, nullptr, 153, 167, 58, 58, -1, -1, 0,
          SOH_TOUCH_ANCHOR_RIGHT | SOH_TOUCH_ANCHOR_BOTTOM },
        { "openmap", "Map", SOH_TOUCH_ACTION_CUSTOM, "test.open_map", 0.5f, 32, 52, 36, -1, -1,
          0x141a24, SOH_TOUCH_FLAG_UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
        { "move", "Move", SOH_TOUCH_ACTION_DISABLED, nullptr, 0.15f, 0.8f, 132, 132, -1, 0, 0, 0 },
    };
    SOHModTouchStyle style = { sizeof(SOHModTouchStyle) };
    style.key = "test.layout";
    style.label = "Test Layout";
    style.baseStyle = SOH_TOUCH_STYLE_GAMECUBE;
    style.controls = controls;
    style.controlCount = 4;
    style.jumpControlKey = "cd";
    assert(ModTouch_RegisterStyle(&style));
    assert(!ModTouch_RegisterStyle(&style)); // duplicate refused

    const Style* found = FindStyleByKey("test.layout");
    assert(found != nullptr && found->id == SOH_TOUCH_STYLE_FIRST_MOD);
    assert(ResolveStyle(3, "test.layout") == found->id); // key wins over id
    assert(BaseStyle(found->id) == 2);
    assert(std::string(BindingCvar(found->id, 0)) == "gSettings.TouchControls.Bindings.test.layout.a");
    assert(DefaultAction(found->id, 0) == SOH_TOUCH_ACTION_A);
    assert(DefaultAction(found->id, 3) == SOH_TOUCH_ACTION_MANUAL_JUMP);
    assert(DefaultAction(found->id, 5) == TouchHud::Disabled); // cu absent, no inherit
    assert(std::string(BindingLabel(found->id, 3)) == "Y");
    assert(HasBindableControl(found->id, 0) && !HasBindableControl(found->id, 5));
    assert(HasFixedJumpControl(found->id) && JumpIndex(found->id, 0) == 3);
    assert(std::string(PlacementKey(found->id)) == "preset.test.layout");
    std::string encoded = EncodeControls(found->id);
    assert(encoded.rfind("v1 inherit=0 base=2\n", 0) == 0);
    assert(encoded.find("openmap|Map|-1|test.open_map|") != std::string::npos);

    // A style naming an unregistered action is refused whole.
    static const SOHModTouchControl badControls[] = {
        { "x", "X", SOH_TOUCH_ACTION_CUSTOM, "test.missing", 0.5f, 0.5f, 40, 40, -1, -1, 0, 0 },
    };
    SOHModTouchStyle bad = style;
    bad.key = "test.bad";
    bad.controls = badControls;
    bad.controlCount = 1;
    bad.jumpControlKey = nullptr;
    assert(!ModTouch_RegisterStyle(&bad));
    assert(FindStyleByKey("test.bad") == nullptr);

    // Dispatch: press dropped under menu capture, release always runs.
    QueueAction("test.open_map", true);
    DispatchQueued(true);
    assert(presses == 0);
    QueueAction("test.open_map", true);
    QueueAction("test.open_map", false);
    DispatchQueued(false);
    assert(presses == 1 && releases == 1);
    QueueAction("test.unregistered", true);
    DispatchQueued(false);
    assert(presses == 1);

    // Layout: custom-only build anchors, utility flag, settings/eye guarantee.
    std::vector<TouchHud::CustomControl> custom;
    for (const auto& c : found->controls) {
        TouchHud::CustomControl out;
        out.key = c.key; out.label = c.label; out.customAction = c.customAction;
        out.action = c.action; out.slot = c.slot; out.stick = c.stick;
        out.x = c.x; out.y = c.y; out.w = c.width; out.h = c.height;
        out.color = c.color; out.flags = c.flags;
        custom.push_back(out);
    }
    TouchHud::Placement placement;
    std::array<int32_t, TouchHud::BindingCount> bindings;
    for (int i = 0; i < TouchHud::BindingCount; ++i) bindings[i] = DefaultAction(found->id, i);
    TouchHud::Layout layout;
    layout.build(found->id, 844, 390, { 47, 0, 47, 21 }, 1, 0, false, true, placement, bindings,
                 &custom, found->baseStyle, false);
    assert(layout.find("a") != nullptr && layout.find("openmap") != nullptr);
    assert(layout.find("openmap")->utility);
    assert(layout.find("openmap")->customAction == "test.open_map");
    assert(layout.find("settings") != nullptr); // guaranteed
    assert(layout.find("eye") != nullptr);      // guaranteed
    // A is docked: centre 99 units left of the right safe edge (844-47).
    float unit = layout.unit;
    assert(std::abs(layout.find("a")->bounds.cx() - (844 - 47 - 99 * unit)) < 1.5f);

    // ReDemake-shaped utility bar (933 preset4gc3): six utility segments form
    // one contiguous bar, segment clamped 40..52 units, centred in the gap
    // between the move stick and the X button; fairy keeps its mod label.
    std::vector<TouchHud::CustomControl> bar;
    auto push = [&bar](const char* key, const char* label, int action, float x, float y, float w, float h,
                       int stick, uint32_t flags) {
        TouchHud::CustomControl c;
        c.key = key; c.label = label; c.action = action; c.x = x; c.y = y; c.w = w; c.h = h;
        c.stick = stick; c.flags = flags;
        bar.push_back(c);
    };
    constexpr uint32_t RB = SOH_TOUCH_ANCHOR_RIGHT | SOH_TOUCH_ANCHOR_BOTTOM;
    constexpr uint32_t RT = SOH_TOUCH_ANCHOR_RIGHT | SOH_TOUCH_ANCHOR_TOP;
    constexpr uint32_t UT = SOH_TOUCH_FLAG_UTILITY | SOH_TOUCH_ANCHOR_BOTTOM;
    push("b", "X", SOH_TOUCH_ACTION_SWORD_B, 187, 77, 58, 58, -1, RB);
    push("fairy", "Z", SOH_TOUCH_ACTION_ITEM_DOWN, 63, 95, 78, 46, -1, RT);
    const char* barKeys[6] = { "start", "aim", "openmap", "journal", "navi", "settings" };
    for (int i = 0; i < 6; i++)
        push(barKeys[i], barKeys[i], i == 0 ? SOH_TOUCH_ACTION_PAUSE : SOH_TOUCH_ACTION_DISABLED,
             0.335f + 0.07f * i, 32, 52, 36, -1, UT);
    push("move", "Move", SOH_TOUCH_ACTION_DISABLED, 0.15f, 0.80f, 132, 132, 0, 0);
    std::array<int32_t, TouchHud::BindingCount> barBindings;
    for (int i = 0; i < TouchHud::BindingCount; ++i) barBindings[i] = DefaultAction(found->id, i);
    barBindings[1] = SOH_TOUCH_ACTION_SWORD_B;   // b
    barBindings[13] = SOH_TOUCH_ACTION_PAUSE;    // start
    barBindings[14] = SOH_TOUCH_ACTION_ITEM_DOWN; // fairy: not Navi, label must stay "Z"
    TouchHud::Layout barLayout;
    // Wide screen, large Size: unit caps at 1.15 for the GameCube basis.
    barLayout.build(found->id, 2400, 1080, { 0, 0, 0, 0 }, 1.5f, 0, false, true, placement, barBindings,
                    &bar, 2, false);
    assert(barLayout.unit <= 1.15f + 0.001f);
    assert(barLayout.find("fairy")->label == "Z");
    float seg = barLayout.find("start")->bounds.w / barLayout.unit;
    assert(seg >= 40.f && seg <= 52.f);
    for (int i = 1; i < 6; i++) {
        auto* prev = barLayout.find(barKeys[i - 1]);
        auto* cur = barLayout.find(barKeys[i]);
        assert(std::abs(cur->bounds.x - (prev->bounds.x + prev->bounds.w)) < 0.5f); // contiguous
        assert(std::abs(cur->bounds.cy() - prev->bounds.cy()) < 0.5f);
    }
    float gapLeft = barLayout.find("move")->bounds.x + barLayout.find("move")->bounds.w + 8 * barLayout.unit;
    float gapRight = barLayout.find("b")->bounds.x - 8 * barLayout.unit;
    float barCx = (barLayout.find("start")->bounds.x +
                   barLayout.find("settings")->bounds.x + barLayout.find("settings")->bounds.w) / 2;
    assert(std::abs(barCx - (gapLeft + gapRight) / 2) < 1.5f);
    return 0;
}
