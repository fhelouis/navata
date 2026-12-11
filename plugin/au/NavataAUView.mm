// FCP NAVATA - finestra dell'Audio Unit: l'host chiede la vista a questa classe (kAudioUnitProperty_CocoaUI).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <Cocoa/Cocoa.h>

#include "../ui/WebEditor.h"
#include "NavataAU.h"

@interface FCPNavataAUViewFactory : NSObject <AUCocoaUIBase>
@end

@implementation FCPNavataAUViewFactory
- (unsigned)interfaceVersion { return 0; }
- (NSString*)description { return @"FCP NAVATA"; }
- (NSView*)uiViewForAudioUnit:(AudioUnit)au withSize:(NSSize)size {
    void* core = nullptr;
    UInt32 sz = sizeof core;
    if (AudioUnitGetProperty(au, kNavataAUPropertyCore, kAudioUnitScope_Global, 0, &core, &sz) || !core) return nil;
    // il rack si scala da solo; sotto la misura predefinita le scritte diventano troppo piccole
    double w = size.width >= kNavataEditorWidth ? size.width : kNavataEditorWidth;
    double h = size.height >= kNavataEditorHeight ? size.height : kNavataEditorHeight;
    void* v = navataCreateEditor((navata::NavataCore*)core, navataUiDir(), w, h);
    return (__bridge_transfer NSView*)v;
}
@end
