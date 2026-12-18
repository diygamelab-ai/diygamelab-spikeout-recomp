// Convert approved transparent art to the DIY TileGen card's ARGB pixels.
// swift tools/diy-portrait-header.swift INPUT.png OUTPUT.hpp
import AppKit
let input=URL(fileURLWithPath:CommandLine.arguments[1])
let output=URL(fileURLWithPath:CommandLine.arguments[2])
let side=144
let bitmap=NSBitmapImageRep(bitmapDataPlanes:nil,pixelsWide:side,pixelsHigh:side,bitsPerSample:8,samplesPerPixel:4,hasAlpha:true,isPlanar:false,colorSpaceName:.deviceRGB,bytesPerRow:side*4,bitsPerPixel:32)!
NSGraphicsContext.saveGraphicsState()
NSGraphicsContext.current=NSGraphicsContext(bitmapImageRep:bitmap)
NSGraphicsContext.current!.imageInterpolation = .high
NSImage(contentsOf:input)!.draw(in:NSRect(x:0,y:0,width:side,height:side))
NSGraphicsContext.restoreGraphicsState()
var s="// Generated from assets/character-art/mikhail-selection.png by tools/diy-portrait-header.swift.\n#pragma once\n#include <array>\n#include <cstdint>\nnamespace m3::games {\ninline constexpr int kMikhailSelectionPortraitSize = 144;\ninline constexpr std::array<uint32_t, 144 * 144> kMikhailSelectionPortrait{\n"
for y in 0..<side {
    for x in 0..<side {
        let c=bitmap.colorAt(x:x,y:y)!.usingColorSpace(.deviceRGB)!
        let a=c.alphaComponent
        var p:UInt32=0
        if a > 0.005 {
            // Blend the edge against this card's panel; retain empty pixels for native background/flash.
            let r=UInt32((c.redComponent*a*255 + 22*(1-a)).rounded())
            let g=UInt32((c.greenComponent*a*255 + 23*(1-a)).rounded())
            let b=UInt32((c.blueComponent*a*255 + 29*(1-a)).rounded())
            p=0xFF000000 | (r << 16) | (g << 8) | b
        }
        s += String(format:"0x%08Xu,",p)
        if x % 8 == 7 {s += "\n"}
    }
}
s += "};\n} // namespace m3::games\n"
try! s.write(to:output,atomically:true,encoding:.utf8)
