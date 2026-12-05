#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include "noqeri/rhi_platform.h"
#include <cmath>
#include <memory>
#include <mutex>
#include <unordered_map>
namespace {
struct Device {
    id<MTLDevice> dev=nil;
    id<MTLCommandQueue> queue=nil;
    id<MTLTexture> color=nil,depth=nil;
    id<MTLBuffer> vertices=nil,readback=nil;
    id<MTLRenderPipelineState> pso[2]={nil,nil};
    id<MTLDepthStencilState> ds=nil;
    NSUInteger w=0,h=0,cap=0,pitch=0;
    bool failed=false;
    id<MTLLibrary> library(const char* path){
        NSString* name=[NSString stringWithUTF8String:path];if(!name)return nil;
        NSError* error=nil;NSString* source=[NSString stringWithContentsOfFile:name encoding:NSUTF8StringEncoding error:&error];
        if(!source||source.length>4*1024*1024)return nil;
        return [dev newLibraryWithSource:source options:nil error:&error];
    }
    bool pipeline(id<MTLFunction> vs,const char* path,id<MTLRenderPipelineState>& out){
        auto lib=library(path);if(!lib)return false;
        id<MTLFunction> fs=[lib newFunctionWithName:@"noe_fragment"];if(!fs)return false;
        MTLRenderPipelineDescriptor* desc=[MTLRenderPipelineDescriptor new];desc.vertexFunction=vs;desc.fragmentFunction=fs;
        desc.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;desc.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
        MTLVertexDescriptor* vd=[MTLVertexDescriptor vertexDescriptor];vd.attributes[0].format=MTLVertexFormatFloat4;vd.attributes[0].bufferIndex=0;vd.layouts[0].stride=16;vd.layouts[0].stepFunction=MTLVertexStepFunctionPerVertex;desc.vertexDescriptor=vd;
        NSError* error=nil;out=[dev newRenderPipelineStateWithDescriptor:desc error:&error];return out!=nil;
    }
    bool open(NSUInteger width,NSUInteger height,NSUInteger capacity,const char* vs,const char* fa,const char* fb){
        w=width;h=height;cap=capacity;pitch=(w*4+255)&~NSUInteger(255);
        dev=MTLCreateSystemDefaultDevice();if(!dev)return false;
        queue=[dev newCommandQueue];if(!queue)return false;
        MTLTextureDescriptor* c=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:w height:h mipmapped:NO];c.usage=MTLTextureUsageRenderTarget;c.storageMode=MTLStorageModePrivate;
        color=[dev newTextureWithDescriptor:c];c.pixelFormat=MTLPixelFormatDepth32Float;depth=[dev newTextureWithDescriptor:c];
        vertices=[dev newBufferWithLength:cap*16 options:MTLResourceStorageModeShared];readback=[dev newBufferWithLength:pitch*h options:MTLResourceStorageModeShared];
        if(!color||!depth||!vertices||!readback)return false;
        MTLDepthStencilDescriptor* dd=[MTLDepthStencilDescriptor new];dd.depthCompareFunction=MTLCompareFunctionLess;dd.depthWriteEnabled=YES;ds=[dev newDepthStencilStateWithDescriptor:dd];if(!ds)return false;
        auto lib=library(vs);if(!lib)return false;id<MTLFunction> v=[lib newFunctionWithName:@"noe_vertex"];return v&&pipeline(v,fa,pso[0])&&pipeline(v,fb,pso[1]);
    }
    int64_t draw(const double* clip,NSUInteger count,NSUInteger split,uint32_t* pixels){
        if(failed)return -4;
        auto* v=static_cast<float*>(vertices.contents);
        for(uint64_t i=0;i<count*4;i++){if(!std::isfinite(clip[i])||std::abs(clip[i])>1e12)return -1;v[i]=float(clip[i]);}
        id<MTLCommandBuffer> command=[queue commandBuffer];if(!command)return -3;
        MTLRenderPassDescriptor* rp=[MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture=color;rp.colorAttachments[0].loadAction=MTLLoadActionClear;rp.colorAttachments[0].storeAction=MTLStoreActionStore;rp.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,1);
        rp.depthAttachment.texture=depth;rp.depthAttachment.loadAction=MTLLoadActionClear;rp.depthAttachment.storeAction=MTLStoreActionDontCare;rp.depthAttachment.clearDepth=1;
        id<MTLRenderCommandEncoder> enc=[command renderCommandEncoderWithDescriptor:rp];if(!enc)return -3;
        [enc setDepthStencilState:ds];[enc setCullMode:MTLCullModeNone];[enc setVertexBuffer:vertices offset:0 atIndex:0];
        if(split){[enc setRenderPipelineState:pso[0]];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:split];}
        if(count>split){[enc setRenderPipelineState:pso[1]];[enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:split vertexCount:count-split];}
        [enc endEncoding];
        id<MTLBlitCommandEncoder> blit=[command blitCommandEncoder];if(!blit)return -3;
        [blit copyFromTexture:color sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(w,h,1) toBuffer:readback destinationOffset:0 destinationBytesPerRow:pitch destinationBytesPerImage:pitch*h];[blit endEncoding];
        [command commit];[command waitUntilCompleted];if(command.status!=MTLCommandBufferStatusCompleted){failed=true;return -4;}
        auto* rgba=static_cast<const uint8_t*>(readback.contents);
        for(NSUInteger y=0;y<h;y++)for(NSUInteger x=0;x<w;x++){auto* p=rgba+y*pitch+4*x;pixels[y*w+x]=(uint32_t(p[3])<<24)|(uint32_t(p[0])<<16)|(uint32_t(p[1])<<8)|p[2];}
        return 0;
    }
};
std::mutex guard;std::unordered_map<int64_t,std::unique_ptr<Device>> devices;int64_t next=1;
}
extern "C" int64_t nq_rhi_open(uint64_t backend,uint64_t w,uint64_t h,uint64_t cap,uint64_t vs,uint64_t fa,uint64_t fb){
    @autoreleasepool {
        if(backend!=4||!w||!h||w>4096||h>4096||cap<3||cap>1000000||!vs||!fa||!fb)return -1;
        try{auto r=std::make_unique<Device>();if(!r->open(w,h,cap,reinterpret_cast<const char*>(uintptr_t(vs)),reinterpret_cast<const char*>(uintptr_t(fa)),reinterpret_cast<const char*>(uintptr_t(fb))))return -2;
            std::lock_guard<std::mutex> lock(guard);if(next==INT64_MAX)return -3;auto id=next++;devices.emplace(id,std::move(r));return id;}catch(...){return -3;}
    }
}
extern "C" int64_t nq_rhi_draw(int64_t id,const double* clip,uint64_t n,uint64_t split,uint32_t* pixels,uint64_t capacity){
    @autoreleasepool {
        std::lock_guard<std::mutex> lock(guard);auto it=devices.find(id);if(it==devices.end())return -1;auto& r=*it->second;
        if(!clip||!pixels||n>r.cap||n%3||split>n||split%3||capacity<r.w*r.h)return -1;return r.draw(clip,n,split,pixels);
    }
}
extern "C" int64_t nq_rhi_close(int64_t id){@autoreleasepool {std::lock_guard<std::mutex> lock(guard);return devices.erase(id)?0:-1;}}
