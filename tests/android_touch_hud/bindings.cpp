#define CVAR_PREFIX_SETTING "gSettings"
#include "../../soh/soh/Enhancements/controls/TouchHudBindings.h"
#include <cassert>
#include <set>
int main() {
    using namespace TouchHud;
    assert(BindingCount == 16 && Navi == 5 && ToggleMap == 16);
    assert(ManualJump == 17);
    assert(Modifier1 == 18 && Modifier2 == 19);
    assert(DefaultStyle == 3 && MaxStyle == 4 && ReDemakeStyle == 4);
    assert(Sprint == 20 && ShowOcarinaSongs == 21 && ActionCount == 22);
    assert(ActionMask(Sprint) == 0x10000000 && ActionMask(ShowOcarinaSongs) == 0x04000000);
    assert(ActionSlot(Sprint) == -1 && ActionSlot(ShowOcarinaSongs) == -1);
    assert(JumpIndex(2,1) == 4 && JumpIndex(2,2) == 2 && JumpIndex(2,3) == 3);
    assert(JumpIndex(1,1) == 2 && JumpIndex(3,3) == 4);
    assert(JumpIndex(4,1) == 2 && JumpIndex(4,2) == 3 && JumpIndex(4,3) == 4);
    assert(SprintIndex(4,1) == 2 && SprintIndex(4,2) == 3 && SprintIndex(4,3) == 4);
    assert(std::string(JumpCvar(4)) != JumpCvar(3));
    assert(std::string(SprintCvar(4)) != SprintCvar(3));
    assert(JumpIndex(2,0) == -1 && JumpIndex(0,1) == -1 && JumpIndex(2,99) == -1);
    assert(std::string(JumpCvar(1)) != JumpCvar(2));
    assert(DefaultAction(2,5) == Disabled && DefaultAction(2,7) == Disabled);
    assert(DefaultAction(2,14) == Navi && DefaultAction(2,15) == ToggleMap);
    assert(DefaultAction(1,15) == ToggleMap && DefaultAction(1,14) == Disabled);
    assert(DefaultAction(3,15) == ToggleMap);
    assert(DefaultAction(3,2) == ItemDown && DefaultAction(3,3) == ItemLeft);
    assert(DefaultAction(3,4) == Shield && DefaultAction(3,8) == ItemRight);
    assert(DefaultAction(1,2) == ItemLeft && DefaultAction(1,3) == ItemDown);
    assert(DefaultAction(2,2) == ItemLeft && DefaultAction(2,3) == ItemDown);
    assert(DefaultAction(2,2) == ItemLeft && DefaultAction(2,3) == ItemDown && DefaultAction(2,4) == ItemRight);
    for (int style=1; style<=3; ++style) {
        std::set<int> actions;
        for (int i=0; i<BindingCount; ++i) {
            int action = DefaultAction(style,i);
            assert(action >= Disabled && action < ActionCount);
            if (action != Disabled) assert(actions.insert(action).second);
        }
    }
    {
        const int expected[BindingCount] = {ActionA,SwordB,ItemLeft,ManualJump,ItemRight,Disabled,
            Target,ExtraL,ItemRight,DpadUp,DpadDown,DpadLeft,DpadRight,Pause,ItemDown,ToggleMap};
        int itemRightCount = 0;
        for (int i=0; i<BindingCount; ++i) {
            assert(DefaultAction(4,i) == expected[i]);
            if (expected[i] == ItemRight) ++itemRightCount;
        }
        assert(itemRightCount == 2); // RB and next-item intentionally share ItemRight.
    }
    assert(std::string(BindingCvar(2,14)) == "gSettings.TouchControls.Bindings.2.fairy");
    assert(std::string(BindingCvar(1,0)) != BindingCvar(2,0));
    assert(std::string(BindingCvar(4,3)) == "gSettings.TouchControls.Bindings.4.cd");
    assert(std::string(BindingCvar(4,14)) == "gSettings.TouchControls.Bindings.4.fairy");
}
