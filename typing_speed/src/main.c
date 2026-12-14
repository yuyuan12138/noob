#include <ApplicationServices/ApplicationServices.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

typedef long NSInteger;
typedef unsigned long NSUInteger;

#define MAX_EVENTS   4096
#define HISTORY_LEN  120
#define TIMER_SEC    0.05
#define WINDOW_MS    5000

// 环形缓冲区记录击键毫秒时间戳
static uint64_t g_timestamps[MAX_EVENTS];
static size_t   g_head       = 0;
static size_t   g_count      = 0;

// 统计指标与历史曲线
static float    g_history[HISTORY_LEN] = {0};
static float    g_cur_wpm    = 0.0f;
static float    g_cur_kpm    = 0.0f;
static float    g_peak_wpm   = 0.0f;
static uint64_t g_total_keys = 0;

static CFMachPortRef g_tap  = NULL;
static id            g_app  = nil;
static id            g_view = nil;

static inline uint64_t NowMs(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000ULL;
}

static void RecordKeystroke(uint64_t now_ms) {
    g_timestamps[g_head] = now_ms;
    g_head = (g_head + 1) % MAX_EVENTS;
    if (g_count < MAX_EVENTS) {
        g_count++;
    }
    g_total_keys++;
}

// 全局只读键盘事件回调：纯旁路统计，不影响其他程序输入
static CGEventRef KeyEventCallback(CGEventTapProxy proxy, CGEventType type,
                                   CGEventRef event, void *refcon) {
    (void)proxy;
    (void)refcon;

    // 若系统因休眠或超时临时禁用了 Tap，自动重新激活
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        if (g_tap) {
            CGEventTapEnable(g_tap, true);
        }
        return event;
    }

    if (type != kCGEventKeyDown) {
        return event;
    }

    // 过滤长按键盘产生的自动连发
    if (CGEventGetIntegerValueField(event, kCGKeyboardEventAutorepeat) != 0) {
        return event;
    }

    CGEventFlags flags = CGEventGetFlags(event);
    int64_t keycode    = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);

    // 全局退出快捷键：Control + Option + Q (ANSI Q 的硬件键码为 12)
    if ((flags & kCGEventFlagMaskControl) &&
        (flags & kCGEventFlagMaskAlternate) &&
        keycode == 12) {
        ((void (*)(id, SEL, id))objc_msgSend)(g_app, sel_registerName("terminate:"), nil);
        return event;
    }

    // 过滤 Command / Control 组合快捷键（如 Cmd+C / Cmd+V），避免虚高计入打字速度
    if ((flags & kCGEventFlagMaskCommand) || (flags & kCGEventFlagMaskControl)) {
        return event;
    }

    RecordKeystroke(NowMs());
    return event;
}

// 基于 5 秒滑动窗口更新实时速度并推入历史曲线
static void UpdateMetrics(void) {
    uint64_t now = NowMs();
    size_t recent = 0;

    for (size_t i = 0; i < g_count; i++) {
        size_t idx = (g_head + MAX_EVENTS - 1 - i) % MAX_EVENTS;
        uint64_t ts = g_timestamps[idx];
        if (now >= ts && (now - ts) <= WINDOW_MS) {
            recent++;
        } else {
            break;
        }
    }

    g_cur_kpm = (float)recent * (60000.0f / (float)WINDOW_MS);
    g_cur_wpm = g_cur_kpm / 5.0f;
    if (g_cur_wpm > g_peak_wpm) {
        g_peak_wpm = g_cur_wpm;
    }

    for (int i = 0; i < HISTORY_LEN - 1; i++) {
        g_history[i] = g_history[i + 1];
    }
    g_history[HISTORY_LEN - 1] = g_cur_wpm;
}

// 使用 CoreText 在指定坐标绘制抗锯齿文本
static void DrawTextLine(CGContextRef ctx, const char *text, const char *fontName,
                         CGFloat size, CGFloat r, CGFloat g, CGFloat b,
                         CGFloat x, CGFloat y) {
    CFStringRef cfText = CFStringCreateWithCString(kCFAllocatorDefault, text, kCFStringEncodingUTF8);
    CFStringRef cfFont = CFStringCreateWithCString(kCFAllocatorDefault, fontName, kCFStringEncodingUTF8);
    CTFontRef font     = CTFontCreateWithName(cfFont, size, NULL);
    CGColorRef color   = CGColorCreateGenericRGB(r, g, b, 1.0);

    CFStringRef keys[]   = { kCTFontAttributeName, kCTForegroundColorAttributeName };
    CFTypeRef   values[] = { font, color };
    CFDictionaryRef attrs = CFDictionaryCreate(
        kCFAllocatorDefault, (const void **)keys, (const void **)values, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks
    );

    CFAttributedStringRef attrStr = CFAttributedStringCreate(kCFAllocatorDefault, cfText, attrs);
    CTLineRef line = CTLineCreateWithAttributedString(attrStr);

    CGContextSetTextMatrix(ctx, CGAffineTransformIdentity);
    CGContextSetTextPosition(ctx, x, y);
    CTLineDraw(line, ctx);

    CFRelease(line);
    CFRelease(attrStr);
    CFRelease(attrs);
    CGColorRelease(color);
    CFRelease(font);
    CFRelease(cfFont);
    CFRelease(cfText);
}

// 自定义 NSView 的 drawRect: 回调（使用 CoreGraphics 绘制 HUD 界面）
static void DrawHUDView(id self, SEL _cmd, CGRect dirtyRect) {
    (void)self;
    (void)_cmd;
    (void)dirtyRect;

    id nsCtx = ((id (*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSGraphicsContext"), sel_registerName("currentContext")
    );
    CGContextRef ctx = ((CGContextRef (*)(id, SEL))objc_msgSend)(
        nsCtx, sel_registerName("CGContext")
    );

    const CGFloat W = 280.0;
    const CGFloat H = 115.0;

    // 1. 圆角半透明深色卡片背景与外边框
    CGRect bgRect = CGRectInset(CGRectMake(0, 0, W, H), 0.5, 0.5);
    CGPathRef bgPath = CGPathCreateWithRoundedRect(bgRect, 10.0, 10.0, NULL);

    CGContextSetRGBFillColor(ctx, 24.0 / 255.0, 24.0 / 255.0, 37.0 / 255.0, 0.88);
    CGContextAddPath(ctx, bgPath);
    CGContextFillPath(ctx);

    CGContextSetRGBStrokeColor(ctx, 69.0 / 255.0, 71.0 / 255.0, 90.0 / 255.0, 0.95);
    CGContextSetLineWidth(ctx, 1.0);
    CGContextAddPath(ctx, bgPath);
    CGContextStrokePath(ctx);
    CGPathRelease(bgPath);

    // 2. 顶部实时数值文本（Cocoa 坐标系原点在左下角）
    char mainBuf[32];
    snprintf(mainBuf, sizeof(mainBuf), "%.0f WPM", g_cur_wpm);
    DrawTextLine(ctx, mainBuf, "HelveticaNeue-Bold", 21.0,
                 137.0 / 255.0, 180.0 / 255.0, 250.0 / 255.0, 14.0, 81.0);

    char topRightBuf[48];
    snprintf(topRightBuf, sizeof(topRightBuf), "%.0f KPM  |  Peak %.0f", g_cur_kpm, g_peak_wpm);
    DrawTextLine(ctx, topRightBuf, "Menlo-Regular", 10.5,
                 166.0 / 255.0, 173.0 / 255.0, 200.0 / 255.0, 134.0, 93.0);

    char subRightBuf[48];
    snprintf(subRightBuf, sizeof(subRightBuf), "Keys: %llu  (Ctrl+Opt+Q)",
             (unsigned long long)g_total_keys);
    DrawTextLine(ctx, subRightBuf, "Menlo-Regular", 10.0,
                 127.0 / 255.0, 132.0 / 255.0, 156.0 / 255.0, 134.0, 78.0);

    // 3. 底部折线面积图区域
    const CGFloat chartL = 12.0;
    const CGFloat chartB = 12.0;
    const CGFloat chartW = W - 24.0;
    const CGFloat chartH = 56.0;

    CGRect chartRect = CGRectMake(chartL, chartB, chartW, chartH);
    CGPathRef chartPath = CGPathCreateWithRoundedRect(chartRect, 6.0, 6.0, NULL);
    CGContextSetRGBFillColor(ctx, 30.0 / 255.0, 30.0 / 255.0, 46.0 / 255.0, 0.95);
    CGContextAddPath(ctx, chartPath);
    CGContextFillPath(ctx);
    CGPathRelease(chartPath);

    // 中线参考虚线
    CGFloat dash[] = {3.0, 3.0};
    CGContextSaveGState(ctx);
    CGContextSetLineDash(ctx, 0.0, dash, 2);
    CGContextSetRGBStrokeColor(ctx, 49.0 / 255.0, 50.0 / 255.0, 68.0 / 255.0, 1.0);
    CGContextSetLineWidth(ctx, 1.0);
    CGContextMoveToPoint(ctx, chartL + 4.0, chartB + chartH * 0.5);
    CGContextAddLineToPoint(ctx, chartL + chartW - 4.0, chartB + chartH * 0.5);
    CGContextStrokePath(ctx);
    CGContextRestoreGState(ctx);

    // 动态纵轴上限（最低 60 WPM，自动向上缩放适配高速输入）
    float maxScale = 60.0f;
    for (int i = 0; i < HISTORY_LEN; i++) {
        if (g_history[i] > maxScale) {
            maxScale = g_history[i] * 1.15f;
        }
    }

    // 构建面积填充路径与顶部折线路径
    CGMutablePathRef areaPath = CGPathCreateMutable();
    CGMutablePathRef linePath = CGPathCreateMutable();

    CGPathMoveToPoint(areaPath, NULL, chartL, chartB);
    for (int i = 0; i < HISTORY_LEN; i++) {
        CGFloat x = chartL + ((CGFloat)i / (CGFloat)(HISTORY_LEN - 1)) * chartW;
        float ratio = g_history[i] / maxScale;
        if (ratio > 1.0f) ratio = 1.0f;
        CGFloat y = chartB + (CGFloat)ratio * (chartH - 4.0);

        CGPathAddLineToPoint(areaPath, NULL, x, y);
        if (i == 0) {
            CGPathMoveToPoint(linePath, NULL, x, y);
        } else {
            CGPathAddLineToPoint(linePath, NULL, x, y);
        }
    }
    CGPathAddLineToPoint(areaPath, NULL, chartL + chartW, chartB);
    CGPathCloseSubpath(areaPath);

    CGContextSetRGBFillColor(ctx, 137.0 / 255.0, 180.0 / 255.0, 250.0 / 255.0, 0.22);
    CGContextAddPath(ctx, areaPath);
    CGContextFillPath(ctx);

    CGContextSetRGBStrokeColor(ctx, 166.0 / 255.0, 227.0 / 255.0, 161.0 / 255.0, 1.0);
    CGContextSetLineWidth(ctx, 2.0);
    CGContextSetLineJoin(ctx, kCGLineJoinRound);
    CGContextSetLineCap(ctx, kCGLineCapRound);
    CGContextAddPath(ctx, linePath);
    CGContextStrokePath(ctx);

    CGPathRelease(areaPath);
    CGPathRelease(linePath);
}

static void TimerCallback(CFRunLoopTimerRef timer, void *info) {
    (void)timer;
    (void)info;
    UpdateMetrics();
    if (g_view) {
        ((void (*)(id, SEL, BOOL))objc_msgSend)(g_view, sel_registerName("setNeedsDisplay:"), YES);
    }
}

int main(void) {
    // 1. 安装只读全局键盘事件监听（必须在授权“辅助功能”后才能成功创建）
    CGEventMask mask = CGEventMaskBit(kCGEventKeyDown);
    g_tap = CGEventTapCreate(
        kCGSessionEventTap,
        kCGHeadInsertEventTap,
        kCGEventTapOptionListenOnly,
        mask,
        KeyEventCallback,
        NULL
    );

    if (!g_tap) {
        fprintf(stderr,
                "创建键盘监听失败：请在「系统设置 -> 隐私与安全性 -> 辅助功能」中授权当前终端或可执行文件。\n");
        return 1;
    }

    CFRunLoopSourceRef runLoopSource = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, g_tap, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), runLoopSource, kCFRunLoopCommonModes);
    CGEventTapEnable(g_tap, true);

    // 2. 初始化无 Dock 图标的后台辅助应用实例（永不抢夺输入焦点）
    g_app = ((id (*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSApplication"), sel_registerName("sharedApplication")
    );
    // NSApplicationActivationPolicyAccessory = 1
    ((void (*)(id, SEL, NSInteger))objc_msgSend)(g_app, sel_registerName("setActivationPolicy:"), 1);
    ((void (*)(id, SEL))objc_msgSend)(g_app, sel_registerName("finishLaunching"));

    // 3. 创建置顶、透明、鼠标穿透的无边框悬浮窗（停靠在主屏右下角）
    const CGFloat hudW = 280.0;
    const CGFloat hudH = 115.0;
    CGRect screenBounds = CGDisplayBounds(CGMainDisplayID());
    CGFloat posX = screenBounds.size.width - hudW - 20.0;
    CGFloat posY = 48.0;

    id win = ((id (*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSWindow"), sel_registerName("alloc")
    );
    // styleMask = 0 (Borderless), backing = 2 (NSBackingStoreBuffered)
    win = ((id (*)(id, SEL, CGRect, NSUInteger, NSUInteger, BOOL))objc_msgSend)(
        win,
        sel_registerName("initWithContentRect:styleMask:backing:defer:"),
        CGRectMake(posX, posY, hudW, hudH),
        0, 2, NO
    );

    ((void (*)(id, SEL, NSInteger))objc_msgSend)(
        win, sel_registerName("setLevel:"), CGWindowLevelForKey(kCGStatusWindowLevelKey)
    );
    ((void (*)(id, SEL, BOOL))objc_msgSend)(win, sel_registerName("setOpaque:"), NO);

    id clearColor = ((id (*)(id, SEL))objc_msgSend)(
        (id)objc_getClass("NSColor"), sel_registerName("clearColor")
    );
    ((void (*)(id, SEL, id))objc_msgSend)(win, sel_registerName("setBackgroundColor:"), clearColor);

    // 开启鼠标穿透，点击悬浮窗区域会直接作用于下方窗口
    ((void (*)(id, SEL, BOOL))objc_msgSend)(win, sel_registerName("setIgnoresMouseEvents:"), YES);
    ((void (*)(id, SEL, BOOL))objc_msgSend)(win, sel_registerName("setHasShadow:"), YES);

    // 跨所有桌面空间显示，且不参与 Cmd+Tab 窗口切换
    // CanJoinAllSpaces (1<<0) | Stationary (1<<4) | IgnoresCycle (1<<6)
    NSUInteger behavior = (1 << 0) | (1 << 4) | (1 << 6);
    ((void (*)(id, SEL, NSUInteger))objc_msgSend)(
        win, sel_registerName("setCollectionBehavior:"), behavior
    );

    // 4. 动态注册自定义 NSView 子类挂载绘图函数
    Class viewCls = objc_allocateClassPair(objc_getClass("NSView"), "TypingHUDView", 0);
    class_addMethod(viewCls, sel_registerName("drawRect:"),
                    (IMP)DrawHUDView, "v@:{CGRect={CGPoint=dd}{CGSize=dd}}");
    objc_registerClassPair(viewCls);

    g_view = ((id (*)(id, SEL))objc_msgSend)((id)viewCls, sel_registerName("alloc"));
    g_view = ((id (*)(id, SEL, CGRect))objc_msgSend)(
        g_view, sel_registerName("initWithFrame:"), CGRectMake(0, 0, hudW, hudH)
    );
    ((void (*)(id, SEL, id))objc_msgSend)(win, sel_registerName("setContentView:"), g_view);

    // orderFrontRegardless 在不激活本进程的情况下显示窗口
    ((void (*)(id, SEL))objc_msgSend)(win, sel_registerName("orderFrontRegardless"));

    // 5. 启动 250ms 刷新定时器并进入主事件循环
    CFRunLoopTimerRef timer = CFRunLoopTimerCreate(
        kCFAllocatorDefault, CFAbsoluteTimeGetCurrent() + TIMER_SEC, TIMER_SEC,
        0, 0, TimerCallback, NULL
    );
    CFRunLoopAddTimer(CFRunLoopGetMain(), timer, kCFRunLoopCommonModes);

    ((void (*)(id, SEL))objc_msgSend)(g_app, sel_registerName("run"));

    CFRelease(timer);
    CFRelease(runLoopSource);
    CFRelease(g_tap);
    return 0;
}
