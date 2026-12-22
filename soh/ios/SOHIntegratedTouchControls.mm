#import <UIKit/UIKit.h>
#import <CoreText/CoreText.h>
#include "SOHiOSTouchControls.h"
#include "soh/Enhancements/controls/TouchHud.h"
#include "soh/Enhancements/controls/TouchHudLayout.h"
#include "soh/Enhancements/RemakeControls/RemakeControls.h"
#include <atomic>

namespace {
std::atomic<int> requestedStyle{0};
struct Config { int style=0; float scale=1,opacity=.55f; bool left=true,right=true,transparent=false; };
Config current;
CGRect TouchRect(TouchHud::Bounds b) { return CGRectMake(b.x,b.y,b.w,b.h); }
UIColor* Color(uint32_t rgb,CGFloat alpha=1) {
    return [UIColor colorWithRed:((rgb>>16)&255)/255.0 green:((rgb>>8)&255)/255.0 blue:(rgb&255)/255.0 alpha:alpha];
}
NSString* Text(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()]; }
NSString* LayoutKey(int style) { return [NSString stringWithFormat:@"SOHIntegratedTouchLayout.%d",style]; }
TouchHud::Placement Load(int style) {
    TouchHud::Placement result;
    id data=[NSUserDefaults.standardUserDefaults objectForKey:LayoutKey(style)];
    if(![data isKindOfClass:NSDictionary.class] || [data count]>64) return result;
    for(id key in data) {
        if(![key isKindOfClass:NSString.class] || [key length]>16) continue;
        id value=data[key];
        if(![value isKindOfClass:NSArray.class] || [value count]!=4) continue;
        bool valid=true;for(id n in value) if(![n isKindOfClass:NSNumber.class]) valid=false;
        if(!valid) continue;
        std::string k=[key UTF8String];
        if([value[0] floatValue]>=0 && [value[1] floatValue]>=0)
            result.set(k,[value[0] floatValue],[value[1] floatValue],[value[2] floatValue]);
        result.show(k,[value[3] boolValue]);
    }
    return result;
}
void Save(int style,const TouchHud::Placement& p) {
    NSMutableDictionary* data=[NSMutableDictionary dictionary];
    for(auto& [key,pos]:p.positions) data[Text(key)]=@[@(pos[0]),@(pos[1]),@(pos[2]),@(p.visible(key))];
    for(auto& key:p.hidden) if(!data[Text(key)]) data[Text(key)]=@[@(-1),@(-1),@(1),@NO];
    [NSUserDefaults.standardUserDefaults setObject:data forKey:LayoutKey(style)];
}
UIFont* TouchFont(CGFloat size) {
    static dispatch_once_t once;
    dispatch_once(&once,^{
        NSURL* url=[NSBundle.mainBundle URLForResource:@"FiraSansCondensed-Bold" withExtension:@"ttf" subdirectory:@"fonts"];
        if(url) CTFontManagerRegisterFontsForURL((__bridge CFURLRef)url,kCTFontManagerScopeProcess,nullptr);
        url=[NSBundle.mainBundle URLForResource:@"MaterialSymbolsRounded-Regular" withExtension:@"ttf" subdirectory:@"fonts"];
        if(url) CTFontManagerRegisterFontsForURL((__bridge CFURLRef)url,kCTFontManagerScopeProcess,nullptr);
    });
    return [UIFont fontWithName:@"FiraSansCondensed-Bold" size:size] ?: [UIFont boldSystemFontOfSize:size];
}
}

@interface SOHIntegratedTouchOverlay : UIView {
    TouchHud::Layout _layout;
    TouchHud::Placement _placement,_saved,_gestureStart;
    std::array<int32_t,TouchHud::BindingCount> _bindings;
    std::map<uintptr_t,std::string> _fingers;
    std::string _selected,_dragKey;
    uintptr_t _editorFinger;
    int _state,_corner;
    float _dragX,_dragY,_resizeX,_resizeY,_resizeW,_resizeH,_resizeScale,_fixedX,_fixedY;
    CGRect _toolbar[7];
    BOOL _editing,_shown,_suspended,_menuVisible;
    std::map<std::string,uint32_t> _sentMasks;
    uintptr_t _songsFinger,_ringFinger;
    int _stripBase,_stripCount,_stripTapOffset,_stripRingStart,_quickSizePercent;
    float _stripStartX;
    BOOL _stripMoved,_stripRing,_stripRingMoved,_stripSlider,_stripSliderStep;
    Config _config;
    CADisplayLink* _displayLink;
}
- (void)configure:(Config)config;
- (void)setMenuVisible:(BOOL)visible;
- (void)startEditing;
- (void)cancelInputs;
- (void)shutdown;
@end

@implementation SOHIntegratedTouchOverlay
- (instancetype)initWithFrame:(CGRect)frame {
    if((self=[super initWithFrame:frame])) {
        self.backgroundColor=UIColor.clearColor;self.multipleTouchEnabled=YES;self.opaque=NO;
        self.accessibilityLabel=@"Integrated touch controller";
        _shown=YES;_corner=-1;_quickSizePercent=125;
        _displayLink=[CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
        [_displayLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(suspend:)
            name:UIApplicationWillResignActiveNotification object:nil];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(resume:)
            name:UIApplicationDidBecomeActiveNotification object:nil];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(suspend:)
            name:UISceneWillDeactivateNotification object:nil];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(resume:)
            name:UISceneDidActivateNotification object:nil];
    }
    return self;
}
- (void)shutdown { TouchHud_SetRegularHudVisible(NO);[self cancelInputs];[_displayLink invalidate];_displayLink=nil;[NSNotificationCenter.defaultCenter removeObserver:self]; }
- (void)suspend:(NSNotification*)note { if(_editing)[self finishEditing:NO];_suspended=YES;[self cancelInputs]; }
- (void)resume:(NSNotification*)note { _suspended=NO;[self rebuild]; }
- (void)configure:(Config)config {
    [self cancelInputs];
    if(_editing)[self finishEditing:NO];
    if(_config.style!=config.style) { _placement=Load(config.style);_shown=YES; }
    _config=config;
    TouchHud_GetBindings(_config.style,_bindings.data(),_bindings.size());
    [self rebuild];
}
- (void)setMenuVisible:(BOOL)visible {
    if(_menuVisible!=visible) { _menuVisible=visible;[self cancelInputs];[self rebuild]; }
}
- (void)tick:(CADisplayLink*)link {
    if(_suspended||self.hidden||!self.window) return;
    int next=TouchHud_GetState();
    if(((next^_state)&255)!=0) {
        [self cancelInputs];
        _state=next;TouchHud_GetBindings(_config.style,_bindings.data(),_bindings.size());[self rebuild];
    } else _state=next;
    [self publish];[self setNeedsDisplay];
}
- (void)layoutSubviews { [super layoutSubviews];[self cancelInputs];[self rebuild]; }
- (void)safeAreaInsetsDidChange { [super safeAreaInsetsDidChange];[self setNeedsLayout]; }
- (void)rebuild {
    UIEdgeInsets s=self.safeAreaInsets;
    _layout.build(_config.style,self.bounds.size.width,self.bounds.size.height,
        {(float)s.left,(float)s.top,(float)s.right,(float)s.bottom},_config.scale,_state,_editing,_shown,_placement,_bindings);
    float u=std::min(_layout.unit,_layout.width/500.f),gap=6*u;
    float w=std::min(84*u,(_layout.width-_layout.left-_layout.right-6*gap)/7),x=(_layout.width-7*w-6*gap)/2;
    for(int i=0;i<7;i++) _toolbar[i]=CGRectMake(x+i*(w+gap),_layout.top+32*u,w,40*u);
    [self publish];[self setNeedsDisplay];
}
- (void)publish {
    TouchHud_SetRegularHudVisible(!_shown&&!_editing);
    std::array<float,32> anchors{};bool navi=false;
    if(_layout.width<=0||_layout.height<=0) return;
    for(auto& c:_layout.controls) if(c.slot>=0&&_placement.visible(c.key)) {
        anchors[c.slot*3]=c.bounds.cx()/_layout.width;anchors[c.slot*3+1]=c.bounds.cy()/_layout.height;
        anchors[c.slot*3+2]=std::min(c.bounds.w,c.bounds.h)*.76f/_layout.height;
        if(c.slot==8)navi=c.key=="fairy"||c.key=="map"||(_config.style==3&&c.key=="cu");
    }
    auto* map = _layout.find("map");
    const float mapRight = map ? (map->bounds.x+map->bounds.w)/_layout.width : .68f;
    float diamondBottom = .0f;
    for (auto& c : _layout.controls) {
        if (_placement.visible(c.key) && (c.key=="a" || c.key=="b" || c.key=="cl" || c.key=="cd" ||
            (_config.style!=3 && c.key=="cr"))) {
            diamondBottom=std::max(diamondBottom,(c.bounds.y+c.bounds.h)/_layout.height);
        }
    }
    if(_config.style==4) { anchors[30]=.72f;anchors[31]=.86f; }
    else {
        anchors[30]=(1+mapRight)*.5f;
        anchors[31]=(1+(diamondBottom>0?diamondBottom:.89f))*.5f;
    }
    TouchHud_SetLayout(anchors.data(),anchors.size(),_shown&&!_editing&&!_suspended&&!_menuVisible&&!(_state&1),navi);
}
- (BOOL)floating:(const TouchHud::Control&)c { return c.stick==0?_config.left:c.stick==1&&_config.right; }
- (BOOL)pressed:(const std::string&)key { for(auto& [finger,k]:_fingers)if(k==key)return YES;return NO; }
- (uint32_t)effectiveMask:(const TouchHud::Control&)c {
    if(_config.style==4&&(_state&128)&&!(_state&1)) {
        if(c.key=="a")return 0x8000;
        if(c.key=="cd")return 4;
        if(c.key=="cr")return 1;
        if(c.key=="cl")return 2;
        if(c.key=="fairy")return 8;
    }
    return c.mask;
}
- (void)releaseControl:(TouchHud::Control&)c {
    if(c.stick==0)TouchHud_SetStick(0,0);
    else if(c.stick==1)SOHiOS_SetCameraStick(0,0);
    else {
        auto sent=_sentMasks.find(c.key);
        uint32_t mask=sent==_sentMasks.end()?c.mask:sent->second;
        if(mask)TouchHud_SetButton(mask,NO);
        if(sent!=_sentMasks.end())_sentMasks.erase(sent);
    }
    c.dx=c.dy=0;
}
- (void)cancelInputs {
    for(auto& c:_layout.controls)[self releaseControl:c];
    _fingers.clear();_sentMasks.clear();_songsFinger=0;_ringFinger=0;
    if(_stripSlider){RemakeControls_TouchSetSizePercent(_quickSizePercent,true);_stripSlider=NO;}
    TouchHud_Reset();SOHiOS_SetCameraStick(0,0);
}
- (void)moveStick:(TouchHud::Control&)c point:(CGPoint)p {
    float r=std::min(c.bounds.w,c.bounds.h)*.34f;
    c.dx=(p.x-c.cx)/r;c.dy=(p.y-c.cy)/r;float length=hypot(c.dx,c.dy);
    if(length>1) { c.dx/=length;c.dy/=length; }
    if(c.stick==0)TouchHud_SetStick(lround(c.dx*85),lround(-c.dy*85));
    else SOHiOS_SetCameraStick(c.dx,c.dy);
}
- (void)startEditing {
    if(_editing||_config.style==0)return;
    [self cancelInputs];_saved=_placement;_editing=YES;_selected.clear();_dragKey.clear();
    if(_menuVisible)SOHiOS_RequestMenuToggle();
    [self rebuild];UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification,
        @"Drag controls to move. Add brings back a removed control, Remove hides the selected one, minus and plus resize it, corner handles also resize. Save, Reset, and Cancel are at the top.");
}
- (void)finishEditing:(BOOL)save {
    if(save)Save(_config.style,_placement);else _placement=_saved;
    _editing=NO;_dragKey.clear();_editorFinger=0;_corner=-1;[self cancelInputs];[self rebuild];
}
- (void)toggleSelected {
    if(_selected.empty()||_selected=="settings"||_selected=="eye")return;
    _placement.show(_selected,!_placement.visible(_selected));[self rebuild];
}
- (void)addHidden {
    for(auto& c:_layout.controls) if(!_placement.visible(c.key)&&c.key!="settings"&&c.key!="eye") {
        _selected=c.key;_placement.show(c.key,true);[self rebuild];return;
    }
}
- (void)resizeSelected:(float)factor {
    auto c=_layout.find(_selected);if(!_editing||!c)return;
    auto old=_placement.positions.find(_selected);
    float scale=std::clamp((old==_placement.positions.end()?1:old->second[2])*factor,.5f,2.f);
    _placement.set(_selected,c->bounds.cx()/_layout.width,c->bounds.cy()/_layout.height,scale);
    [self rebuild];
}
- (BOOL)ocarinaNotes { return _config.style==4&&(_state&128)&&!(_state&1); }
- (BOOL)noteKey:(const std::string&)key {
    return key=="a"||key=="cd"||key=="cr"||key=="cl"||key=="fairy";
}
- (BOOL)barKey:(const std::string&)key {
    return key=="start"||key=="aim"||key=="map"||key=="navi"||key=="settings";
}
- (NSString*)glyphLabel:(const TouchHud::Control&)c {
    int family=(_state>>25)&7;
    if(family==0||_editing)return Text(c.label);
    int face=-1;NSString* shoulder=nil;
    if(_config.style==4) {
        if(c.key=="a")face=0;else if(c.key=="b")face=2;else if(c.key=="cd")face=3;else if(c.key=="l")face=1;
        else if(c.key=="cl")shoulder=@"LB";else if(c.key=="z")shoulder=@"LT";
        else if(c.key=="r")shoulder=@"RB";else if(c.key=="fairy")shoulder=@"RT";
    } else if(_config.style==2) {
        if(c.key=="a")face=0;else if(c.key=="b")face=1;else if(c.key=="cl")face=3;else if(c.key=="cr")face=2;
        else if(c.key=="cd")shoulder=@"RT";else if(c.key=="z")shoulder=@"LB";else if(c.key=="r")shoulder=@"RB";
    } else if(_config.style==1) {
        if(c.key=="a")face=0;else if(c.key=="b")face=1;
        else if(c.key=="z")shoulder=@"LT";else if(c.key=="l")shoulder=@"LB";else if(c.key=="r")shoulder=@"RB";
    } else {
        if(c.key=="a")face=0;else if(c.key=="b")face=1;else if(c.key=="cl")face=2;else if(c.key=="cd")face=3;
        else if(c.key=="cr")shoulder=@"RT";else if(c.key=="z")shoulder=@"LT";
        else if(c.key=="l")shoulder=@"LB";else if(c.key=="r")shoulder=@"RB";
    }
    if(face>=0) {
        if(family==2)return @[@"\u2715",@"\u25cb",@"\u25a1",@"\u25b3"][face];
        if(family==3)return @[@"B",@"A",@"Y",@"X"][face];
        return @[@"A",@"B",@"X",@"Y"][face];
    }
    if(shoulder) {
        if(family==2) {
            if([shoulder isEqualToString:@"LB"])return @"L1";
            if([shoulder isEqualToString:@"RB"])return @"R1";
            if([shoulder isEqualToString:@"LT"])return @"L2";
            if([shoulder isEqualToString:@"RT"])return @"R2";
        }
        if(family==3) {
            if([shoulder isEqualToString:@"LB"])return @"L";
            if([shoulder isEqualToString:@"RB"])return @"R";
            if([shoulder isEqualToString:@"LT"])return @"ZL";
            if([shoulder isEqualToString:@"RT"])return @"ZR";
        }
        return shoulder;
    }
    return Text(c.label);
}
- (void)drawLabel:(NSString*)label rect:(CGRect)rect size:(CGFloat)size color:(UIColor*)color align:(NSTextAlignment)align {
    NSMutableParagraphStyle* paragraph=[NSMutableParagraphStyle new];paragraph.alignment=align;
    UIFont* font=TouchFont(size);
    [label drawInRect:rect withAttributes:@{NSFontAttributeName:font,NSForegroundColorAttributeName:color,NSParagraphStyleAttributeName:paragraph}];
}
- (void)drawRect:(CGRect)rect {
    if(_suspended)return;
    CGContextRef context=UIGraphicsGetCurrentContext();float u=_layout.unit;
    if(_editing) { [Color(0x080b12,.94) setFill];UIRectFill(self.bounds); }
    if(_config.style==3&&(_shown||_editing)&&(_editing||(!(_state&1)&&!_menuVisible))&&(_editing||_placement.visible("pad"))) {
        auto pad=_layout.find("pad");if(pad) {
            CGRect b=TouchRect(pad->bounds);
            // Match Android's modern_touch_cross vector, including rounded inner corners.
            const CGPoint outline[]={{75.57,0},{146.21,0},{146.21,75.57},{221.78,75.57},
                {221.78,146.21},{146.21,146.21},{146.21,221.78},{75.57,221.78},
                {75.57,146.21},{0,146.21},{0,75.57},{75.57,75.57}};
            CGMutablePathRef shape=CGPathCreateMutable();
            CGPathMoveToPoint(shape,nullptr,75.57,37.785);
            for(int i=0;i<12;i++) {
                CGPoint corner=outline[i],next=outline[(i+1)%12];
                CGPathAddArcToPoint(shape,nullptr,corner.x,corner.y,next.x,next.y,i%3==2?5.41:11.5);
            }
            CGPathCloseSubpath(shape);
            CGAffineTransform transform=CGAffineTransformMake(b.size.width/221.78,0,0,b.size.height/221.78,b.origin.x,b.origin.y);
            UIBezierPath* cross=[UIBezierPath bezierPathWithCGPath:shape];CGPathRelease(shape);
            [cross applyTransform:transform];
            CGContextSaveGState(context);
            if(!_editing) for(const auto& direction:_layout.controls)
                if(TouchHud::DpadDirection(direction.key)&&!_placement.visible(direction.key)) {
                    UIBezierPath* clip=[UIBezierPath bezierPathWithRect:self.bounds];
                    [clip appendPath:[UIBezierPath bezierPathWithRect:TouchRect(direction.bounds)]];
                    clip.usesEvenOddFillRule=YES;[clip addClip];
                }
            CGFloat alpha=_editing?(_placement.visible("pad")?.75:.25):_config.opacity;
            [Color(0xffffff,std::min(1.0,alpha*(37.0/255.0)/.28)) setStroke];
            cross.lineWidth=2.5*b.size.width/221.78;[cross stroke];
            CGContextRestoreGState(context);
        }
    }
    if(_config.style==4&&!_editing&&![self ocarinaNotes]&&!(_state&1)&&!_menuVisible) {
        CGRect bar=CGRectNull;
        for(auto& c:_layout.controls) if([self barKey:c.key]&&_placement.visible(c.key))
            bar=CGRectIsNull(bar)?TouchRect(c.bounds):CGRectUnion(bar,TouchRect(c.bounds));
        if(!CGRectIsNull(bar)) {
            bar=CGRectInset(bar,-3*u,-3*u);
            UIBezierPath* path=[UIBezierPath bezierPathWithRoundedRect:bar cornerRadius:12*u];
            [Color(0x10141c,_config.opacity*.84) setFill];[path fill];
            [Color(0x8a919c,_config.opacity*.63) setStroke];path.lineWidth=1.2*u;[path stroke];
        }
    }
    for(auto& c:_layout.controls) {
        if(c.key=="pad")continue;
        bool visible=_placement.visible(c.key),down=[self pressed:c.key];
        if(!_editing&&(!visible||(((_state&1)||_menuVisible)&&c.key!="settings"&&c.key!="eye")))continue;
        if(!_editing&&_config.style==1&&c.stick==1)continue;
        if(!_editing&&[self ocarinaNotes]&&![self noteKey:c.key]&&c.stick<0&&c.key!="settings"&&
           c.key!="eye"&&c.key!="start"&&c.key!="map"&&!TouchHud::DpadDirection(c.key))continue;
        if(!_editing&&c.stick>=0&&[self floating:c]&&!down)continue;
        bool content=!_editing&&c.slot>=0&&(_state&(1<<(8+c.slot)));
        bool transparent=!_editing&&c.stick>=0&&(_config.transparent||[self floating:c]);
        CGRect b=TouchRect(c.bounds);bool round=c.stick>=0||fabs(c.bounds.w-c.bounds.h)<.5f;
        UIBezierPath* path=round?[UIBezierPath bezierPathWithOvalInRect:b]:[UIBezierPath bezierPathWithRoundedRect:b cornerRadius:12*u];
        bool barSegment=_config.style==4&&!_editing&&![self ocarinaNotes]&&[self barKey:c.key];
        if(barSegment) {
            if(down) {
                [Color(0xffffff,.25) setFill];
                [[UIBezierPath bezierPathWithRoundedRect:b cornerRadius:9*u] fill];
            }
        } else if(!(_config.style==3&&TouchHud::DpadDirection(c.key))) {
            [Color(c.color,transparent?0:_editing?(visible?.74:.18):_config.opacity*(content?.12:.70)) setFill];[path fill];
            [Color(_editing&&_selected==c.key?0xffcf64:c.color,transparent?0:_editing?1:_config.opacity) setStroke];
            path.lineWidth=(_selected==c.key?3:1.5)*u;[path stroke];
        }
        if(c.stick>=0&&!_editing) {
            [UIColor.whiteColor setFill];CGRect knob=CGRectMake(c.cx+c.dx*c.bounds.w*.34f-12*u,c.cy+c.dy*c.bounds.h*.34f-12*u,24*u,24*u);
            [[UIBezierPath bezierPathWithOvalInRect:knob] fill];continue;
        }
        if(barSegment) {
            float cx=CGRectGetMidX(b),cy=CGRectGetMidY(b)-6*u,r=8*u;
            CGContextRef ctx=UIGraphicsGetCurrentContext();
            CGContextSetLineWidth(ctx,1.8*u);[UIColor.whiteColor setStroke];[UIColor.whiteColor setFill];
            if(c.key=="start") {
                UIRectFill(CGRectMake(cx-5*u,cy-r,3.5*u,2*r));
                UIRectFill(CGRectMake(cx+1.5*u,cy-r,3.5*u,2*r));
            } else if(c.key=="aim") {
                [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(cx-r*1.3,cy-r*.75,r*2.6,r*1.5)] stroke];
                [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(cx-3*u,cy-3*u,6*u,6*u)] fill];
            } else if(c.key=="map") {
                CGContextStrokeRect(ctx,CGRectMake(cx-r,cy-r*.8,2*r,r*1.6));
                CGContextMoveToPoint(ctx,cx-r/3,cy-r*.8);CGContextAddLineToPoint(ctx,cx-r/3,cy+r*.8);
                CGContextMoveToPoint(ctx,cx+r/3,cy-r*.8);CGContextAddLineToPoint(ctx,cx+r/3,cy+r*.8);
                CGContextStrokePath(ctx);
            } else if(c.key=="navi") {
                UIBezierPath* star=[UIBezierPath bezierPath];
                [star moveToPoint:CGPointMake(cx,cy-r)];
                [star addLineToPoint:CGPointMake(cx+2.5*u,cy-2.5*u)];
                [star addLineToPoint:CGPointMake(cx+r,cy)];
                [star addLineToPoint:CGPointMake(cx+2.5*u,cy+2.5*u)];
                [star addLineToPoint:CGPointMake(cx,cy+r)];
                [star addLineToPoint:CGPointMake(cx-2.5*u,cy+2.5*u)];
                [star addLineToPoint:CGPointMake(cx-r,cy)];
                [star addLineToPoint:CGPointMake(cx-2.5*u,cy-2.5*u)];
                [star closePath];[Color(0xffdf79) setFill];[star fill];
            } else {
                for(int gx=-1;gx<=1;gx++)for(int gy=-1;gy<=1;gy++)
                    [[UIBezierPath bezierPathWithOvalInRect:CGRectMake(cx+gx*6*u-1.8*u,cy+gy*6*u-1.8*u,3.6*u,3.6*u)] fill];
            }
            float size=9*u;
            CGRect text=CGRectMake(b.origin.x,b.origin.y+b.size.height-4*u-TouchFont(size).lineHeight,b.size.width,TouchFont(size).lineHeight+2);
            [self drawLabel:Text(c.label) rect:text size:size color:UIColor.whiteColor align:NSTextAlignmentCenter];
            continue;
        }
        if([self ocarinaNotes]&&[self noteKey:c.key]) {
            NSString* note=c.key=="a"?@"D":c.key=="cd"?@"F":c.key=="cr"?@"A":c.key=="cl"?@"B":@"D\u2191";
            float size=std::min(c.bounds.w,c.bounds.h)*.44f;
            CGRect text=CGRectMake(b.origin.x,CGRectGetMidY(b)-TouchFont(size).lineHeight/2,b.size.width,TouchFont(size).lineHeight+2);
            [self drawLabel:note rect:text size:size color:UIColor.whiteColor align:NSTextAlignmentCenter];
            continue;
        }
        bool utility=_config.style!=4&&(c.key=="fairy"||c.key=="map"||(_config.style==3&&c.key=="cu"))&&(c.slot==8||c.mask==0x10000);
        if(utility) {
            UIFont* icons=[UIFont fontWithName:@"MaterialSymbolsRounded-Regular" size:std::min(c.bounds.w,c.bounds.h)*.72f];
            NSString* glyph=c.slot==8?@"\ue65f":@"\ue55b";
            if(!icons) { glyph=c.slot==8?@"✦":@"▧";icons=TouchFont(std::min(c.bounds.w,c.bounds.h)*.72f); }
            CGSize size=[glyph sizeWithAttributes:@{NSFontAttributeName:icons}];
            [glyph drawAtPoint:CGPointMake(CGRectGetMidX(b)-size.width/2,CGRectGetMidY(b)-size.height/2)
                withAttributes:@{NSFontAttributeName:icons,NSForegroundColorAttributeName:content?Color(0xffdf79):UIColor.whiteColor}];
            continue;
        }
        float bs=std::min(c.bounds.w,c.bounds.h)/((c.key=="a"&&(_config.style==2||_config.style==4)?74:58)*u);
        bool letter=(c.slot>=0||c.mask==0x01000000||(_config.style==4&&c.key=="l"))&&Text(c.label).length==1;
        float size=(letter?(content?13:c.key=="a"&&(_config.style==2||_config.style==4)?31:24)*bs:13)*u;
        NSString* label=[self glyphLabel:c];
        if(c.label=="◀")label=@"◀\uFE0E";
        if(c.label=="▶")label=@"▶\uFE0E";
        if(_editing&&!visible)label=[label stringByAppendingString:@" (off)"];
        CGFloat line=TouchFont(size).lineHeight;
        CGRect text=content?CGRectMake(b.origin.x,b.origin.y+b.size.height-6*u*bs-line,b.size.width-6*u*bs,line+2):
            CGRectMake(b.origin.x,CGRectGetMidY(b)-line/2,b.size.width,line+2);
        [self drawLabel:label rect:text size:size color:UIColor.whiteColor align:content?NSTextAlignmentRight:NSTextAlignmentCenter];
    }
    if(_editing) {
        auto selected=_layout.find(_selected);
        if(selected) {
            CGRect b=CGRectInset(TouchRect(selected->bounds),-4*u,-4*u);[Color(0xffcf64) setStroke];
            CGContextSetLineWidth(context,1.5*u);CGContextStrokeRect(context,b);
            for(int i=0;i<4;i++) {
                CGPoint p=CGPointMake(i&1?CGRectGetMaxX(b):CGRectGetMinX(b),i&2?CGRectGetMaxY(b):CGRectGetMinY(b));
                UIBezierPath* h=[UIBezierPath bezierPathWithOvalInRect:CGRectMake(p.x-8*u,p.y-8*u,16*u,16*u)];
                [Color(0x273340) setFill];[h fill];[h stroke];
            }
        }
        bool canHide=selected&&_selected!="settings"&&_selected!="eye";
        NSArray* names=@[@"Save",@"Add",canHide&&!_placement.visible(_selected)?@"Show":@"Remove",@"-",@"+",@"Reset",@"Cancel"];
        for(int i=0;i<7;i++) {
            bool disabled=(i==2&&!canHide)||((i==3||i==4)&&_selected.empty());
            [Color(i==0?0x66572c:disabled?0x20252d:0x141a24) setFill];
            UIBezierPath* chip=[UIBezierPath bezierPathWithRoundedRect:_toolbar[i] cornerRadius:_toolbar[i].size.height/2];
            [chip fill];[Color(0xe6c97a) setStroke];chip.lineWidth=1.2*u;[chip stroke];
            float size=std::min(14*u,(float)_toolbar[i].size.width/5);
            CGRect t=_toolbar[i];t.origin.y+=(t.size.height-TouchFont(size).lineHeight)/2;
            [self drawLabel:names[i] rect:t size:size color:disabled?UIColor.grayColor:UIColor.whiteColor align:NSTextAlignmentCenter];
        }
        NSString* title=selected?[NSString stringWithFormat:@"Selected: %@ · %@",Text(selected->label),_placement.visible(_selected)?@"On":@"Off"]:
            @"Drag to move · Add/Remove controls · -/+ or corners resize";
        [self drawLabel:title rect:CGRectMake(0,_toolbar[0].origin.y-23*u,self.bounds.size.width,20*u) size:12*u color:UIColor.whiteColor align:NSTextAlignmentCenter];
    }
}

- (BOOL)ringOpen { return _config.style==4&&(_state&(1<<18))&&!(_state&1)&&!_menuVisible; }
- (float)stripSpacing {
    float h=self.bounds.size.height,scale=_quickSizePercent/100.f;
    float cap=std::max(.18f,(float)self.bounds.size.width/(4.f*h)-.042f*scale);
    return h*std::min(.266f*scale,cap);
}
- (int)stripOffsetAt:(CGPoint)p {
    float h=self.bounds.size.height,spacing=[self stripSpacing];
    float half=h*.168f*(_quickSizePercent/100.f)*.6f;
    if(fabs(p.y-h*.47f)>half)return INT_MIN;
    int k=lround((p.x-self.bounds.size.width*.5f)/spacing);
    if(k<-3||k>3||fabs(p.x-(self.bounds.size.width*.5f+k*spacing))>half)return INT_MIN;
    return k;
}
- (int)ringIndexAt:(CGPoint)p count:(int)count {
    float dx=p.x-self.bounds.size.width*.5f,dy=p.y-self.bounds.size.height*.5f;
    float radius=self.bounds.size.height*std::min(.30f*(_quickSizePercent/100.f),.34f);
    float dist=hypot(dx,dy);
    if(count<=0||dist<radius*.30f||dist>radius*1.7f)return -1;
    double angle=atan2(dy,dx)+M_PI/2;
    if(angle<0)angle+=2*M_PI;
    return (int)lround(angle/(2*M_PI/count))%count;
}
- (BOOL)stripBegin:(CGPoint)p {
    int count=0,sel=-1;RemakeControls_GetRingInfo(&count,&sel);
    if(count<=0)return NO;
    _stripCount=count;
    _quickSizePercent=std::clamp(RemakeControls_QuickSelectSizePercent(),70,180);
    if(RemakeControls_TouchRingActive()) {
        int hit=[self ringIndexAt:p count:count];
        if(hit<0)return NO;
        _stripRing=YES;_stripRingStart=hit;_stripRingMoved=NO;
        RemakeControls_TouchSelect(hit);
        return YES;
    }
    _stripRing=NO;
    int k=[self stripOffsetAt:p];
    if(k==INT_MIN)return NO;
    _stripStartX=p.x;_stripBase=std::max(sel,0);_stripTapOffset=k;_stripMoved=NO;
    return YES;
}
- (void)stripDrag:(CGPoint)p {
    if(_stripRing) {
        int hit=[self ringIndexAt:p count:_stripCount];
        if(hit>=0){if(hit!=_stripRingStart)_stripRingMoved=YES;RemakeControls_TouchSelect(hit);}
        return;
    }
    if(!_stripMoved&&fabs(p.x-_stripStartX)<self.bounds.size.height*.04f)return;
    _stripMoved=YES;
    int index=_stripBase-(int)lround((p.x-_stripStartX)/[self stripSpacing]);
    if(_stripCount>0)RemakeControls_TouchSelect(((index%_stripCount)+_stripCount)%_stripCount);
}
- (void)sliderApply:(CGPoint)p commit:(BOOL)commit initial:(BOOL)initial {
    float h=self.bounds.size.height,cx=self.bounds.size.width*.5f;
    if(!commit&&_stripSliderStep) {
        if(initial)_quickSizePercent+=p.x<cx?-5:5;
    } else if(!commit) {
        float t=(p.x-(cx-h*.21f))/(h*.42f);
        _quickSizePercent=lround(70.f+std::clamp(t,0.f,1.f)*110.f);
    }
    _quickSizePercent=std::clamp(_quickSizePercent,70,180);
    RemakeControls_TouchSetSizePercent(_quickSizePercent,commit);
}
- (BOOL)sliderBegin:(CGPoint)p {
    float h=self.bounds.size.height,cx=self.bounds.size.width*.5f,cy=h*.0825f;
    if(fabs(p.y-cy)>h*.055f||fabs(p.x-cx)>h*.44f)return NO;
    _quickSizePercent=std::clamp(RemakeControls_QuickSelectSizePercent(),70,180);
    _stripSlider=YES;
    _stripSliderStep=fabs(fabs(p.x-cx)-h*.265f)<h*.035f;
    [self sliderApply:p commit:NO initial:YES];
    return YES;
}
- (BOOL)songsHit:(CGPoint)p {
    float rect[6];TouchHud_SongsTouchRect(rect);
    BOOL capsule=rect[0]>.5f,menu=rect[5]>.5f;
    if(!capsule&&!menu)return NO;
    float w=self.bounds.size.width,h=self.bounds.size.height,pad=12;
    BOOL onCapsule=capsule&&p.x>=rect[1]*w-pad&&p.x<=(rect[1]+rect[3])*w+pad&&
        p.y>=rect[2]*h-pad&&p.y<=(rect[2]+rect[4])*h+pad;
    BOOL onPanel=menu&&p.x>=.13f*w&&p.x<=.87f*w&&p.y>=.07f*h&&p.y<=.68f*h;
    return onCapsule||onPanel;
}
- (void)sendSongs:(CGPoint)p phase:(int)phase finger:(uintptr_t)finger {
    TouchMenu_Pointer(p.x/std::max(1.f,(float)self.bounds.size.width),
                      p.y/std::max(1.f,(float)self.bounds.size.height),phase,(int)(finger&0x7fffffff));
}
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    if(_editing)return self;
    if(_suspended||self.hidden)return nil;
    if([self songsHit:point])return self;
    if([self ringOpen]) {
        float h=self.bounds.size.height;
        if(fabs(point.y-h*.0825f)<=h*.055f&&fabs(point.x-self.bounds.size.width*.5f)<=h*.44f)return self;
        int count=0,sel=-1;RemakeControls_GetRingInfo(&count,&sel);
        _quickSizePercent=std::clamp(RemakeControls_QuickSelectSizePercent(),70,180);
        if(count>0&&(RemakeControls_TouchRingActive()?[self ringIndexAt:point count:count]>=0:
                     [self stripOffsetAt:point]!=INT_MIN))return self;
    }
    for(auto& c:_layout.controls) if(c.key!="pad"&&_placement.visible(c.key)&&c.stick<0&&c.bounds.contains(point.x,point.y)&&
        ((!(_state&1)&&!_menuVisible)||c.key=="settings"||c.key=="eye"))return self;
    if(!(_state&1)&&!_menuVisible)for(auto& c:_layout.controls)if(c.stick>=0&&_placement.visible(c.key)&&
        ([self floating:c]?(c.stick==0?point.x<self.bounds.size.width/2:point.x>=self.bounds.size.width/2):c.bounds.contains(point.x,point.y)))return self;
    return nil;
}
- (void)editorBegan:(UITouch*)touch {
    CGPoint p=[touch locationInView:self];if(_editorFinger)return;
    for(int i=0;i<7;i++)if(CGRectContainsPoint(_toolbar[i],p)) {
        if(i==0)[self finishEditing:YES];
        else if(i==1)[self addHidden];
        else if(i==2)[self toggleSelected];
        else if(i==3)[self resizeSelected:.9f];
        else if(i==4)[self resizeSelected:1.1f];
        else if(i==5){_placement={};_selected.clear();[self rebuild];}
        else [self finishEditing:NO];
        return;
    }
    _gestureStart=_placement;_corner=-1;_dragKey.clear();
    auto selected=_layout.find(_selected);
    if(selected) {
        auto b=selected->bounds;
        for(int i=0;i<4;i++)if(hypot(p.x-(i&1?b.x+b.w+4*_layout.unit:b.x-4*_layout.unit),p.y-(i&2?b.y+b.h+4*_layout.unit:b.y-4*_layout.unit))<=16*_layout.unit) {
            _dragKey=_selected;_corner=i;_resizeX=p.x;_resizeY=p.y;_resizeW=b.w;_resizeH=b.h;
            auto old=_placement.positions.find(_selected);_resizeScale=old==_placement.positions.end()?1:old->second[2];
            _fixedX=i&1?b.x:b.x+b.w;_fixedY=i&2?b.y:b.y+b.h;break;
        }
    }
    if(_dragKey.empty()) {
        for(int pass=0;pass<2&&_dragKey.empty();pass++)for(auto& c:_layout.controls)
            if((pass||c.stick<0)&&c.bounds.contains(p.x,p.y)) { _dragKey=_selected=c.key;_dragX=p.x-c.bounds.cx();_dragY=p.y-c.bounds.cy();break; }
    }
    if(!_dragKey.empty())_editorFinger=(uintptr_t)(__bridge void*)touch;
    [self setNeedsDisplay];
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    if(_suspended)return;
    for(UITouch* touch in touches) {
        if(_editing){[self editorBegan:touch];continue;}
        CGPoint p=[touch locationInView:self];
        uintptr_t finger=(uintptr_t)(__bridge void*)touch;
        if(!_songsFinger&&[self songsHit:p]) {
            _songsFinger=finger;[self sendSongs:p phase:0 finger:finger];continue;
        }
        if([self ringOpen]&&!_ringFinger&&[self sliderBegin:p]) {_ringFinger=finger;continue;}
        TouchHud::Control* chosen=nullptr;
        for(auto& c:_layout.controls)if(c.key!="pad"&&c.stick<0&&_placement.visible(c.key)&&![self pressed:c.key]&&c.bounds.contains(p.x,p.y)&&
            ((!(_state&1)&&!_menuVisible)||c.key=="settings"||c.key=="eye")){chosen=&c;break;}
        if(!chosen&&!(_state&1)&&!_menuVisible)for(int pass=0;pass<2&&!chosen;pass++)for(auto& c:_layout.controls)
            if(c.stick>=0&&_placement.visible(c.key)&&![self pressed:c.key]&&([self floating:c]==(pass==1))&&
                (pass?(c.stick==0?p.x<self.bounds.size.width/2:p.x>=self.bounds.size.width/2):c.bounds.contains(p.x,p.y))){chosen=&c;break;}
        if(!chosen&&[self ringOpen]&&!_ringFinger&&[self stripBegin:p]) {_ringFinger=finger;continue;}
        if(!chosen)continue;
        if(chosen->key=="eye"){[self cancelInputs];_shown=!_shown;[self rebuild];continue;}
        if(chosen->key=="settings"){[self cancelInputs];SOHiOS_RequestMenuToggle();continue;}
        _fingers[(uintptr_t)(__bridge void*)touch]=chosen->key;
        if(chosen->stick>=0) {
            if([self floating:*chosen]){chosen->cx=p.x;chosen->cy=p.y;}
            [self moveStick:*chosen point:p];
        } else {
            uint32_t mask=[self effectiveMask:*chosen];
            _sentMasks[chosen->key]=mask;
            TouchHud_SetButton(mask,YES);
        }
    }
    [self publish];[self setNeedsDisplay];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    for(UITouch* touch in touches) {
        uintptr_t id=(uintptr_t)(__bridge void*)touch;CGPoint p=[touch locationInView:self];
        if(_editing) {
            if(id!=_editorFinger||_dragKey.empty())continue;
            float scale=1;auto old=_placement.positions.find(_dragKey);if(old!=_placement.positions.end())scale=old->second[2];
            if(_corner>=0) {
                float sx=_corner&1?1:-1,sy=_corner&2?1:-1;
                scale=TouchHud::ResizedScale(_resizeScale,_resizeW,_resizeH,_resizeW+sx*(p.x-_resizeX),_resizeH+sy*(p.y-_resizeY));
                _placement.set(_dragKey,(_fixedX+sx*_resizeW*scale/_resizeScale/2)/_layout.width,
                    (_fixedY+sy*_resizeH*scale/_resizeScale/2)/_layout.height,scale);
            } else {
                float cx=p.x-_dragX,cy=p.y-_dragY;
                if(fabs(cx-_layout.width/2)<8*_layout.unit)cx=_layout.width/2;
                if(fabs(cy-_layout.height/2)<8*_layout.unit)cy=_layout.height/2;
                _placement.set(_dragKey,cx/_layout.width,cy/_layout.height,scale);
            }
            [self rebuild];
        } else if(id==_songsFinger) {
            [self sendSongs:p phase:1 finger:id];
        } else if(id==_ringFinger&&[self ringOpen]) {
            if(_stripSlider)[self sliderApply:p commit:NO initial:NO];else [self stripDrag:p];
        } else {
            if(id==_songsFinger) {
            [self sendSongs:[touch locationInView:self] phase:cancelled?3:2 finger:id];
            _songsFinger=0;continue;
        }
        if(id==_ringFinger) {
            CGPoint p=[touch locationInView:self];
            if(_stripSlider){[self sliderApply:p commit:YES initial:NO];_stripSlider=NO;}
            else if(!cancelled&&!_stripRing&&!_stripMoved&&_stripTapOffset!=0) {
                int index=_stripBase+_stripTapOffset;
                if(_stripCount>0)RemakeControls_TouchSelect(((index%_stripCount)+_stripCount)%_stripCount);
            } else if(!cancelled&&((!_stripRing&&!_stripMoved&&_stripTapOffset==0)||(_stripRing&&!_stripRingMoved))) {
                RemakeControls_TouchUseFocused();
            }
            _ringFinger=0;continue;
        }
        auto owner=_fingers.find(id);if(owner==_fingers.end())continue;
            auto c=_layout.find(owner->second);if(c&&c->stick>=0)[self moveStick:*c point:p];
        }
    }
    [self setNeedsDisplay];
}
- (void)endTouches:(NSSet<UITouch*>*)touches cancelled:(BOOL)cancelled {
    for(UITouch* touch in touches) {
        uintptr_t id=(uintptr_t)(__bridge void*)touch;
        if(_editing&&id==_editorFinger) {
            if(cancelled)_placement=_gestureStart;
            _editorFinger=0;_dragKey.clear();_corner=-1;[self rebuild];
        }
        auto owner=_fingers.find(id);if(owner==_fingers.end())continue;
        auto c=_layout.find(owner->second);if(c)[self releaseControl:*c];_fingers.erase(owner);
    }
    [self setNeedsDisplay];
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self endTouches:touches cancelled:NO]; }
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self endTouches:touches cancelled:YES]; }
@end

static SOHIntegratedTouchOverlay* integrated;
int SOHiOS_IntegratedTouchStyle() { return requestedStyle.load(); }
void SOHiOS_ConfigureIntegratedTouch(int style,float scale,float opacity,int left,int right,int transparent) {
    requestedStyle=std::clamp(style,0,4);
    Config config{std::clamp(style,0,4),std::clamp(scale,.75f,1.5f),std::clamp(opacity,.15f,1.f),left!=0,right!=0,transparent!=0};
    dispatch_async(dispatch_get_main_queue(),^{current=config;[integrated configure:config];SOHiOS_RefreshOverlay();});
}
void SOHiOS_ApplyIntegratedTouch(void* target,int enabled,int menuVisible) {
    UIWindow* window=(__bridge UIWindow*)target;
    if(!enabled||current.style==0) {
        [integrated shutdown];[integrated removeFromSuperview];integrated=nil;TouchHud_SetRegularHudVisible(NO);TouchHud_Reset();return;
    }
    if(!integrated) {
        integrated=[[SOHIntegratedTouchOverlay alloc] initWithFrame:window.bounds];
        integrated.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
        [integrated configure:current];
    }
    if(integrated.superview!=window){[integrated removeFromSuperview];integrated.frame=window.bounds;[window addSubview:integrated];}
    CGRect bounds = window.bounds;
    if (SOHDuoUsesSplitViewport()) bounds.size.height = floor(bounds.size.height / 2);
    integrated.frame = bounds;
    [integrated setMenuVisible:menuVisible!=0];[window bringSubviewToFront:integrated];
}
void SOHiOS_EditIntegratedTouch() { dispatch_async(dispatch_get_main_queue(),^{[integrated startEditing];}); }
