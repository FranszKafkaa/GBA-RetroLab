#include "internal/text_ocr.hpp"
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#import <CoreML/CoreML.h>
#include <algorithm>
#include <cmath>

namespace retro {
bool text_ocr_available() {
    if (@available(macOS 10.15, *)) return true;
    return false;
}

std::vector<RecognizedWord> recognize_words(const Video::Frame& frame,bool accurate) {
    std::vector<RecognizedWord> words;
    if (@available(macOS 10.15, *)) {
        @autoreleasepool {
            // Nearest-neighbor enlargement preserves low-resolution glyph edges.
            constexpr int scale=4, w=Video::width*scale,h=Video::height*scale;
            std::vector<uint8_t> rgba(w*h*4);
            for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
                auto color=rgb888(frame[(y/scale)*Video::width+x/scale]);
                auto i=4*(y*w+x);
                rgba[i]=uint8_t(color>>16); rgba[i+1]=uint8_t(color>>8);
                rgba[i+2]=uint8_t(color); rgba[i+3]=255;
            }
            auto provider=CGDataProviderCreateWithData(nullptr,rgba.data(),rgba.size(),nullptr);
            auto color_space=CGColorSpaceCreateDeviceRGB();
            auto image=CGImageCreate(w,h,8,32,w*4,color_space,
                CGBitmapInfo(kCGBitmapByteOrderDefault)|CGBitmapInfo(kCGImageAlphaNoneSkipLast),provider,nullptr,false,
                kCGRenderingIntentDefault);
            CGColorSpaceRelease(color_space); CGDataProviderRelease(provider);
            if(!image) return words;
            VNRecognizeTextRequest* request=[[VNRecognizeTextRequest alloc] init];
            request.recognitionLevel=accurate?VNRequestTextRecognitionLevelAccurate:VNRequestTextRecognitionLevelFast;
            request.usesLanguageCorrection=NO;
            request.minimumTextHeight=0.018f;
            // CPU avoids the cold, occasionally unavailable accelerator service
            // when the Studio is launched from a terminal/headless test.
            if (@available(macOS 14.0, *)) {
                NSDictionary* stages=[request supportedComputeStageDevicesAndReturnError:nullptr];
                for (VNComputeStage stage in stages)
                    for (id<MLComputeDeviceProtocol> device in stages[stage])
                        if ([device isKindOfClass:MLCPUComputeDevice.class]) {
                            [request setComputeDevice:device forComputeStage:stage];
                            break;
                        }
            } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
                request.usesCPUOnly=YES;
#pragma clang diagnostic pop
            }
            VNImageRequestHandler* handler=[[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
            CGImageRelease(image);
            NSError* error=nil;
            if(![handler performRequests:@[request] error:&error]) {
                NSLog(@"RetroLab OCR: %@",error.localizedDescription);
                return words;
            }
            for(VNRecognizedTextObservation* observation in request.results) {
                VNRecognizedText* candidate=[[observation topCandidates:1] firstObject];
                if(!candidate || candidate.confidence<0.25f) continue;
                NSString* line=candidate.string;
                NSRegularExpression* tokens=[NSRegularExpression regularExpressionWithPattern:@"\\S+" options:0 error:nullptr];
                for(NSTextCheckingResult* token in [tokens matchesInString:line options:0 range:NSMakeRange(0,line.length)]) {
                    NSError* rangeError=nil;
                    VNRectangleObservation* region=[candidate boundingBoxForRange:token.range error:&rangeError];
                    if(!region) continue;
                    CGRect r=region.boundingBox;
                    TextBounds b{
                        std::clamp(int(std::floor(CGRectGetMinX(r)*Video::width)),0,Video::width),
                        std::clamp(int(std::floor((1-CGRectGetMaxY(r))*Video::height)),0,Video::height),
                        std::clamp(int(std::ceil(CGRectGetMaxX(r)*Video::width)),0,Video::width),
                        std::clamp(int(std::ceil((1-CGRectGetMinY(r))*Video::height)),0,Video::height)};
                    const char* value=[[line substringWithRange:token.range] UTF8String];
                    if(value && b.valid()) words.push_back({value,b,candidate.confidence});
                }
            }
        }
    }
    return words;
}
} // namespace retro
