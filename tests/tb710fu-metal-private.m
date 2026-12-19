// SPDX-License-Identifier: BSD-2-Clause-Patent
// Build with ARC, Foundation, IOKit and Metal for arm64e. Supply an absolute
// NativeMetal executable path and optionally "baseline" for the older driver.
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <dlfcn.h>
#include <unistd.h>

@interface NSObject (NativePort)
- (instancetype)initWithAcceleratorPort:(io_service_t)port;
- (void)unloadShaderCaches;
@end

static id scratch(id<MTLComputePipelineState> ps) {
    Ivar ivar = class_getInstanceVariable(object_getClass(ps), "_pvtmemBO");
    return ivar ? object_getIvar(ps, ivar) : nil;
}

static int test(id<MTLDevice> dev, BOOL baseline) {
    NSError *err = nil;
    // The dynamic read depends on a buffer element. The compiler must keep
    // the whole private array live across the two loops.
    NSString *source = @"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void slide(device const uint *in [[buffer(0)]],device uint *out [[buffer(1)]],"
        "uint i [[thread_position_in_grid]]) {"
        " uint a[128]; uint k = in[i];"
        " for(uint j=0; j<128; ++j) { a[j]=in[(i+j)&255] ^ (j*3u); }"
        " uint s=0; for(uint j=0; j<32; ++j) { s+=a[k&127]; k=(k*17u+s); }"
        " out[i]=s; }";
    id<MTLLibrary> lib = [dev newLibraryWithSource:source options:nil error:&err];
    if (!lib) { NSLog(@"library %@", err); return 10; }
    id<MTLFunction> fn = [lib newFunctionWithName:@"slide"];
    id<MTLCommandQueue> q = [dev newCommandQueue];
    uint32_t input[256];
    for (uint32_t i=0; i<256; ++i) input[i] = 3u + 19u * i;
    id<MTLBuffer> src = [dev newBufferWithBytes:input length:sizeof(input) options:MTLResourceStorageModeShared];
    id<MTLBuffer> dst = [dev newBufferWithLength:sizeof(input) options:MTLResourceStorageModeShared];
    if (!fn || !q || !src || !dst || !dst.contents) return 11;
    __weak id weakBO = nil;
    for (unsigned n=0; n<3; ++n) {
        @autoreleasepool {
            id<MTLComputePipelineState> ps = [dev newComputePipelineStateWithFunction:fn error:&err];
            if (!ps) { NSLog(@"pipeline %@", err); return 12; }
            if (!scratch(ps)) { fprintf(stderr, "no private spill in compiled kernel\n"); return 13; }
            weakBO = scratch(ps);
            [(id)dev unloadShaderCaches];
            id<MTLComputePipelineState> twin = [dev newComputePipelineStateWithFunction:fn error:&err];
            if (!twin || twin == ps || scratch(twin) != weakBO) return 14;
            [(id)dev unloadShaderCaches];
            printf("round=%u shared=1 live=%lu\n", n, (unsigned long)dev.currentAllocatedSize);
            memset(dst.contents, 0, sizeof(input));
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
            [enc setComputePipelineState:ps];
            [enc setBuffer:src offset:0 atIndex:0];
            [enc setBuffer:dst offset:0 atIndex:1];
            [enc dispatchThreadgroups:MTLSizeMake(4,1,1) threadsPerThreadgroup:MTLSizeMake(64,1,1)];
            [enc endEncoding];
            ps = nil;
            twin = nil;
            [cb commit];
            [cb waitUntilCompleted];
            if (cb.status != MTLCommandBufferStatusCompleted) { NSLog(@"command %@", cb.error); return 15; }
            const uint32_t *words = dst.contents;
            for (uint32_t i=0; i<256; ++i) {
                uint32_t s=0, k=input[i];
                for (uint32_t j=0; j<32; ++j) {
                    uint32_t idx=k&127;
                    s += input[(i+idx)&255] ^ (idx*3u);
                    k=k*17u+s;
                }
                if (words[i]!=s) { fprintf(stderr, "mismatch at %u, %u != %u\n", i, words[i], s); return 16; }
            }
        }
        [(id)dev unloadShaderCaches];
        for (unsigned i=0; i<20; ++i) {
            usleep(50000);
            @autoreleasepool { if (!weakBO) break; }
        }
        @autoreleasepool {
            printf("round=%u retained=%d after=%lu mismatch=0/256\n",
                   n, weakBO!=nil, (unsigned long)dev.currentAllocatedSize);
            if (!baseline && weakBO) return 17;
        }
    }
    return 0;
}
int main(int argc, char **argv) { @autoreleasepool {
    if (argc != 2 && (argc != 3 || strcmp(argv[2], "baseline"))) return 64;
    if (!dlopen(argv[1], RTLD_NOW | RTLD_LOCAL)) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    Class klass = NSClassFromString(@"NativeAdrenoMetalDevice");
    Dl_info image = {};
    if (!klass || !dladdr((__bridge const void *)klass, &image) || strcmp(image.dli_fname, argv[1])) return 2;
    io_service_t port = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AGXAccelerator"));
    if (!port) return 3;
    id<MTLDevice> dev = [[klass alloc] initWithAcceleratorPort:port];
    IOObjectRelease(port);
    if (!dev) return 4;
    return test(dev, argc == 3);
}}
