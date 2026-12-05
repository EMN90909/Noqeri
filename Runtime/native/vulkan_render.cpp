#include "noqeri/vulkan_render.h"
#include <vulkan/vulkan.h>
#ifdef NOQERI_VULKAN_WINDOW
#include <SDL.h>
#include <SDL_vulkan.h>
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {
template<class T> T vkinfo(VkStructureType type) { T t{}; t.sType=type; return t; }
struct Buffer { VkBuffer handle=VK_NULL_HANDLE; VkDeviceMemory memory=VK_NULL_HANDLE; void* map=nullptr; VkDeviceSize bytes=0; };
struct Image { VkImage handle=VK_NULL_HANDLE; VkDeviceMemory memory=VK_NULL_HANDLE; VkImageView view=VK_NULL_HANDLE; VkDeviceSize bytes=0; };
struct Render {
    VkInstance instance=VK_NULL_HANDLE;
    VkPhysicalDevice physical=VK_NULL_HANDLE;
    VkDevice device=VK_NULL_HANDLE;
    VkQueue queue=VK_NULL_HANDLE;
    uint32_t family=0, width=0,height=0,maxVertices=0;
    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceMemoryProperties memory{};
    Buffer vertices,readback,upload,instances;
    uint32_t instanceCap=0;
    Image texture;
    uint32_t tw=0,th=0;
    bool textureReady=false;
    uint64_t textureUploads=0;
    VkDescriptorSetLayout textureLayout=VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool=VK_NULL_HANDLE;
    VkDescriptorSet descriptor=VK_NULL_HANDLE;
    VkSampler sampler=VK_NULL_HANDLE;
    Image color,depth;
    VkRenderPass pass=VK_NULL_HANDLE;
    VkFramebuffer framebuffer=VK_NULL_HANDLE;
    VkPipelineLayout layout=VK_NULL_HANDLE;
    VkPipeline pipelines[2]{};
    VkCommandPool pool=VK_NULL_HANDLE;
    VkCommandBuffer cmd=VK_NULL_HANDLE;
    VkFence fence=VK_NULL_HANDLE;
    bool failed=false;
#ifdef NOQERI_VULKAN_WINDOW
    SDL_Window* window=nullptr;
    bool videoRef=false;
    VkSurfaceKHR surface=VK_NULL_HANDLE;
    VkSwapchainKHR swapchain=VK_NULL_HANDLE;
    VkSemaphore acquired=VK_NULL_HANDLE,finished=VK_NULL_HANDLE;
    std::vector<VkImage> swapImages;
    VkExtent2D swapExtent{};
#endif
    ~Render(){
        if(device){
            vkDeviceWaitIdle(device);
#ifdef NOQERI_VULKAN_WINDOW
            if(acquired)vkDestroySemaphore(device,acquired,nullptr);
            if(finished)vkDestroySemaphore(device,finished,nullptr);
            if(swapchain)vkDestroySwapchainKHR(device,swapchain,nullptr);
#endif
            if(fence)vkDestroyFence(device,fence,nullptr);
            if(pool)vkDestroyCommandPool(device,pool,nullptr);
            for(auto p:pipelines)if(p)vkDestroyPipeline(device,p,nullptr);
            if(layout)vkDestroyPipelineLayout(device,layout,nullptr);
            if(descriptorPool)vkDestroyDescriptorPool(device,descriptorPool,nullptr);
            if(textureLayout)vkDestroyDescriptorSetLayout(device,textureLayout,nullptr);
            if(sampler)vkDestroySampler(device,sampler,nullptr);
            if(framebuffer)vkDestroyFramebuffer(device,framebuffer,nullptr);
            if(pass)vkDestroyRenderPass(device,pass,nullptr);
            for(auto* i:{&color,&depth,&texture}){
                if(i->view)vkDestroyImageView(device,i->view,nullptr);
                if(i->handle)vkDestroyImage(device,i->handle,nullptr);
                if(i->memory)vkFreeMemory(device,i->memory,nullptr);
            }
            for(auto* b:{&vertices,&readback,&upload,&instances}){
                if(b->map)vkUnmapMemory(device,b->memory);
                if(b->handle)vkDestroyBuffer(device,b->handle,nullptr);
                if(b->memory)vkFreeMemory(device,b->memory,nullptr);
            }
            vkDestroyDevice(device,nullptr);
        }
        #ifdef NOQERI_VULKAN_WINDOW
        if(surface)vkDestroySurfaceKHR(instance,surface,nullptr);
        #endif
        if(instance)vkDestroyInstance(instance,nullptr);
        #ifdef NOQERI_VULKAN_WINDOW
        if(window)SDL_DestroyWindow(window);
        if(videoRef)SDL_QuitSubSystem(SDL_INIT_VIDEO);
        #endif
    }
    uint32_t memoryType(uint32_t mask,VkMemoryPropertyFlags flags) const{
        for(uint32_t i=0;i<memory.memoryTypeCount;i++)
            if((mask&(1u<<i))&&(memory.memoryTypes[i].propertyFlags&flags)==flags)return i;
        return UINT32_MAX;
    }
    bool buffer(Buffer& b,VkDeviceSize bytes,VkBufferUsageFlags usage){
        auto ci=vkinfo<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        ci.size=bytes;ci.usage=usage;ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;
        if(vkCreateBuffer(device,&ci,nullptr,&b.handle)!=VK_SUCCESS)return false;
        VkMemoryRequirements req{};vkGetBufferMemoryRequirements(device,b.handle,&req);
        auto ai=vkinfo<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        ai.allocationSize=req.size;ai.memoryTypeIndex=memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if(ai.memoryTypeIndex==UINT32_MAX||vkAllocateMemory(device,&ai,nullptr,&b.memory)!=VK_SUCCESS)return false;
        b.bytes=req.size;
        return vkBindBufferMemory(device,b.handle,b.memory,0)==VK_SUCCESS&&vkMapMemory(device,b.memory,0,bytes,0,&b.map)==VK_SUCCESS;
    }
    bool image(Image& i,VkFormat format,VkImageUsageFlags usage,VkImageAspectFlags aspect,uint32_t iw=0,uint32_t ih=0){
        auto ci=vkinfo<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        ci.imageType=VK_IMAGE_TYPE_2D;ci.format=format;ci.extent={iw?iw:width,ih?ih:height,1};ci.mipLevels=1;ci.arrayLayers=1;
        ci.samples=VK_SAMPLE_COUNT_1_BIT;ci.tiling=VK_IMAGE_TILING_OPTIMAL;ci.usage=usage;ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
        if(vkCreateImage(device,&ci,nullptr,&i.handle)!=VK_SUCCESS)return false;
        VkMemoryRequirements req{};vkGetImageMemoryRequirements(device,i.handle,&req);
        auto ai=vkinfo<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        ai.allocationSize=req.size;ai.memoryTypeIndex=memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if(ai.memoryTypeIndex==UINT32_MAX)ai.memoryTypeIndex=memoryType(req.memoryTypeBits,0);
        if(ai.memoryTypeIndex==UINT32_MAX||vkAllocateMemory(device,&ai,nullptr,&i.memory)!=VK_SUCCESS||vkBindImageMemory(device,i.handle,i.memory,0)!=VK_SUCCESS)return false;
        i.bytes=req.size;
        auto vi=vkinfo<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        vi.image=i.handle;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=format;vi.subresourceRange={aspect,0,1,0,1};
        return vkCreateImageView(device,&vi,nullptr,&i.view)==VK_SUCCESS;
    }
    VkShaderModule shader(const char* path){
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        if(!file)return VK_NULL_HANDLE;
        auto n=file.tellg();if(n<20||n>4*1024*1024||n%4!=0)return VK_NULL_HANDLE;
        std::vector<uint32_t> words(static_cast<size_t>(n)/4);
        file.seekg(0);if(!file.read(reinterpret_cast<char*>(words.data()),n)||words[0]!=0x07230203u)return VK_NULL_HANDLE;
        auto ci=vkinfo<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        ci.codeSize=words.size()*4;ci.pCode=words.data();
        VkShaderModule result=VK_NULL_HANDLE;
        return vkCreateShaderModule(device,&ci,nullptr,&result)==VK_SUCCESS?result:VK_NULL_HANDLE;
    }
    bool pipeline(const char* vertex,const char* fragment,VkPipeline& result){
        auto vs=shader(vertex);if(!vs)return false;
        auto fs=shader(fragment);if(!fs){vkDestroyShaderModule(device,vs,nullptr);return false;}
        VkPipelineShaderStageCreateInfo stages[2]={vkinfo<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO),vkinfo<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO)};
        stages[0].stage=VK_SHADER_STAGE_VERTEX_BIT;stages[0].module=vs;stages[0].pName="main";
        stages[1].stage=VK_SHADER_STAGE_FRAGMENT_BIT;stages[1].module=fs;stages[1].pName="main";
        VkVertexInputBindingDescription bind[2]={{0,tw?24u:16u,VK_VERTEX_INPUT_RATE_VERTEX},{1,16,VK_VERTEX_INPUT_RATE_INSTANCE}};
        VkVertexInputAttributeDescription attr[2]={{0,0,VK_FORMAT_R32G32B32A32_SFLOAT,0},{1,instanceCap?1u:0u,instanceCap?VK_FORMAT_R32G32B32A32_SFLOAT:VK_FORMAT_R32G32_SFLOAT,instanceCap?0u:16u}};
        auto vi=vkinfo<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
        vi.vertexBindingDescriptionCount=instanceCap?2:1;vi.pVertexBindingDescriptions=bind;vi.vertexAttributeDescriptionCount=(tw||instanceCap)?2:1;vi.pVertexAttributeDescriptions=attr;
        auto ia=vkinfo<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport viewport{0,0,float(width),float(height),0,1};VkRect2D scissor{{0,0},{width,height}};
        auto vp=vkinfo<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);vp.viewportCount=1;vp.pViewports=&viewport;vp.scissorCount=1;vp.pScissors=&scissor;
        auto raster=vkinfo<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=VK_CULL_MODE_NONE;raster.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;raster.lineWidth=1;
        auto ms=vkinfo<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        auto ds=vkinfo<VkPipelineDepthStencilStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO);ds.depthTestEnable=VK_TRUE;ds.depthWriteEnable=VK_TRUE;ds.depthCompareOp=VK_COMPARE_OP_LESS;
        VkPipelineColorBlendAttachmentState attachment{};attachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT|VK_COLOR_COMPONENT_A_BIT;
        auto blend=vkinfo<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);blend.attachmentCount=1;blend.pAttachments=&attachment;
        auto p=vkinfo<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);p.stageCount=2;p.pStages=stages;p.pVertexInputState=&vi;p.pInputAssemblyState=&ia;p.pViewportState=&vp;p.pRasterizationState=&raster;p.pMultisampleState=&ms;p.pDepthStencilState=&ds;p.pColorBlendState=&blend;p.layout=layout;p.renderPass=pass;
        auto status=vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&p,nullptr,&result);
        vkDestroyShaderModule(device,fs,nullptr);vkDestroyShaderModule(device,vs,nullptr);
        return status==VK_SUCCESS;
    }
#ifdef NOQERI_VULKAN_WINDOW
    bool createSwapchain(){
        VkSurfaceCapabilitiesKHR caps{};
        if(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical,surface,&caps)!=VK_SUCCESS||!(caps.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT))return false;
        uint32_t count=0;
        if(vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&count,nullptr)!=VK_SUCCESS||!count)return false;
        std::vector<VkSurfaceFormatKHR> formats(count);
        if(vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&count,formats.data())!=VK_SUCCESS)return false;
        VkSurfaceFormatKHR chosen{};bool found=false;
        for(auto f:formats){
            if(f.format==VK_FORMAT_UNDEFINED)f.format=VK_FORMAT_R8G8B8A8_UNORM;
            if(f.format!=VK_FORMAT_R8G8B8A8_UNORM&&f.format!=VK_FORMAT_B8G8R8A8_UNORM&&f.format!=VK_FORMAT_B8G8R8A8_SRGB&&f.format!=VK_FORMAT_R8G8B8A8_SRGB)continue;
            VkFormatProperties p{};vkGetPhysicalDeviceFormatProperties(physical,f.format,&p);
            if(!(p.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT))continue;
            chosen=f;found=true;
            if(f.format==VK_FORMAT_R8G8B8A8_UNORM||f.format==VK_FORMAT_B8G8R8A8_UNORM)break;
        }
        VkFormatProperties src{};vkGetPhysicalDeviceFormatProperties(physical,VK_FORMAT_R8G8B8A8_UNORM,&src);
        if(!found||!(src.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT))return false;
        swapExtent=caps.currentExtent;
        if(swapExtent.width==UINT32_MAX){
            int w=0,h=0;SDL_Vulkan_GetDrawableSize(window,&w,&h);if(w<=0||h<=0)return false;
            swapExtent.width=std::clamp(uint32_t(w),caps.minImageExtent.width,caps.maxImageExtent.width);
            swapExtent.height=std::clamp(uint32_t(h),caps.minImageExtent.height,caps.maxImageExtent.height);
        }
        if(!swapExtent.width||!swapExtent.height)return false;
        uint32_t n=caps.minImageCount+1;if(caps.maxImageCount&&n>caps.maxImageCount)n=caps.maxImageCount;
        VkCompositeAlphaFlagBitsKHR alpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        for(auto a:{VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR})if(caps.supportedCompositeAlpha&a){alpha=a;break;}
        auto ci=vkinfo<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
        ci.surface=surface;ci.minImageCount=n;ci.imageFormat=chosen.format;ci.imageColorSpace=chosen.colorSpace;ci.imageExtent=swapExtent;ci.imageArrayLayers=1;ci.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;ci.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.preTransform=caps.currentTransform;ci.compositeAlpha=alpha;ci.presentMode=VK_PRESENT_MODE_FIFO_KHR;ci.clipped=VK_TRUE;ci.oldSwapchain=swapchain;
        VkSwapchainKHR next=VK_NULL_HANDLE;
        if(vkCreateSwapchainKHR(device,&ci,nullptr,&next)!=VK_SUCCESS)return false;
        if(swapchain)vkDestroySwapchainKHR(device,swapchain,nullptr);
        swapchain=next;
        count=0;if(vkGetSwapchainImagesKHR(device,swapchain,&count,nullptr)!=VK_SUCCESS||!count)return false;
        swapImages.resize(count);
        return vkGetSwapchainImagesKHR(device,swapchain,&count,swapImages.data())==VK_SUCCESS;
    }
    bool pump(){
        SDL_Event e;
        while(SDL_PollEvent(&e)){
            if(e.type==SDL_QUIT)return false;
            if(e.type==SDL_WINDOWEVENT&&e.window.windowID==SDL_GetWindowID(window)&&e.window.event==SDL_WINDOWEVENT_CLOSE)return false;
        }
        return true;
    }
#endif
    bool open(uint32_t w,uint32_t h,uint32_t cap,const char* vs,const char* fa,const char* fb,uint32_t textureWidth=0,uint32_t textureHeight=0,uint32_t ic=0,const char* title=nullptr){
        width=w;height=h;maxVertices=cap;tw=textureWidth;th=textureHeight;instanceCap=ic;
        auto app=vkinfo<VkApplicationInfo>(VK_STRUCTURE_TYPE_APPLICATION_INFO);app.pApplicationName="NoeEngine";app.apiVersion=VK_API_VERSION_1_0;
        auto ici=vkinfo<VkInstanceCreateInfo>(VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO);ici.pApplicationInfo=&app;
#ifdef NOQERI_VULKAN_WINDOW
        std::vector<const char*> extensions;
        if(title){
            if(SDL_InitSubSystem(SDL_INIT_VIDEO)!=0)return false;
            videoRef=true;
            window=SDL_CreateWindow(title,SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,int(w),int(h),SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE);
            if(!window)return false;
            unsigned n=0;if(!SDL_Vulkan_GetInstanceExtensions(window,&n,nullptr))return false;
            extensions.resize(n);if(!SDL_Vulkan_GetInstanceExtensions(window,&n,extensions.data()))return false;
            ici.enabledExtensionCount=n;ici.ppEnabledExtensionNames=extensions.data();
        }
#else
        if(title)return false;
#endif
        if(vkCreateInstance(&ici,nullptr,&instance)!=VK_SUCCESS)return false;
#ifdef NOQERI_VULKAN_WINDOW
        if(window&&!SDL_Vulkan_CreateSurface(window,instance,&surface))return false;
#endif
        uint32_t count=0;if(vkEnumeratePhysicalDevices(instance,&count,nullptr)!=VK_SUCCESS||!count)return false;
        std::vector<VkPhysicalDevice> devices(count);if(vkEnumeratePhysicalDevices(instance,&count,devices.data())!=VK_SUCCESS)return false;
        int best=-1;
        for(auto d:devices){
            VkPhysicalDeviceProperties p{};vkGetPhysicalDeviceProperties(d,&p);
            if(w>p.limits.maxFramebufferWidth||h>p.limits.maxFramebufferHeight)continue;
            VkFormatProperties cf{},df{};vkGetPhysicalDeviceFormatProperties(d,VK_FORMAT_R8G8B8A8_UNORM,&cf);vkGetPhysicalDeviceFormatProperties(d,VK_FORMAT_D32_SFLOAT,&df);
            if(!(cf.optimalTilingFeatures&VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)||!(df.optimalTilingFeatures&VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))continue;
            uint32_t n=0;vkGetPhysicalDeviceQueueFamilyProperties(d,&n,nullptr);std::vector<VkQueueFamilyProperties> qs(n);vkGetPhysicalDeviceQueueFamilyProperties(d,&n,qs.data());
            int score=p.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU?3:p.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU?2:p.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU?0:1;
            for(uint32_t i=0;i<n;i++)if(qs[i].queueCount&&(qs[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)){
#ifdef NOQERI_VULKAN_WINDOW
                VkBool32 present=VK_FALSE;
                if(surface&&(vkGetPhysicalDeviceSurfaceSupportKHR(d,i,surface,&present)!=VK_SUCCESS||!present))continue;
#endif
                if(score>best){best=score;physical=d;family=i;properties=p;}break;}
        }
        if(!physical)return false;
        vkGetPhysicalDeviceMemoryProperties(physical,&memory);
        float priority=1;
        auto qi=vkinfo<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);qi.queueFamilyIndex=family;qi.queueCount=1;qi.pQueuePriorities=&priority;
        auto di=vkinfo<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);di.queueCreateInfoCount=1;di.pQueueCreateInfos=&qi;
        #ifdef NOQERI_VULKAN_WINDOW
        const char* swapExt=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        if(surface){di.enabledExtensionCount=1;di.ppEnabledExtensionNames=&swapExt;}
        #endif
        if(vkCreateDevice(physical,&di,nullptr,&device)!=VK_SUCCESS)return false;
        vkGetDeviceQueue(device,family,0,&queue);
#ifdef NOQERI_VULKAN_WINDOW
        if(surface){
            auto si=vkinfo<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
            if(!createSwapchain()||vkCreateSemaphore(device,&si,nullptr,&acquired)!=VK_SUCCESS||vkCreateSemaphore(device,&si,nullptr,&finished)!=VK_SUCCESS)return false;
        }
#endif
        if(!buffer(vertices,VkDeviceSize(cap)*(tw?24:16),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)||!buffer(readback,VkDeviceSize(w)*h*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT))return false;
        if(instanceCap&&!buffer(instances,VkDeviceSize(instanceCap)*16,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT))return false;
        if(!image(color,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT,VK_IMAGE_ASPECT_COLOR_BIT)||!image(depth,VK_FORMAT_D32_SFLOAT,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_IMAGE_ASPECT_DEPTH_BIT))return false;
        VkAttachmentDescription attachments[2]{};
        attachments[0].format=VK_FORMAT_R8G8B8A8_UNORM;attachments[0].samples=VK_SAMPLE_COUNT_1_BIT;attachments[0].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;attachments[0].storeOp=VK_ATTACHMENT_STORE_OP_STORE;attachments[0].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;attachments[0].stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;attachments[0].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;attachments[0].finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        attachments[1].format=VK_FORMAT_D32_SFLOAT;attachments[1].samples=VK_SAMPLE_COUNT_1_BIT;attachments[1].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;attachments[1].storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;attachments[1].stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;attachments[1].stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;attachments[1].initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;attachments[1].finalLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference cr{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},dr{1,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};sub.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;sub.colorAttachmentCount=1;sub.pColorAttachments=&cr;sub.pDepthStencilAttachment=&dr;
        VkSubpassDependency dep[2]{};
        dep[0].srcSubpass=VK_SUBPASS_EXTERNAL;dep[0].dstSubpass=0;dep[0].srcStageMask=VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;dep[0].dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;dep[0].dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep[1].srcSubpass=0;dep[1].dstSubpass=VK_SUBPASS_EXTERNAL;dep[1].srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;dep[1].dstStageMask=VK_PIPELINE_STAGE_TRANSFER_BIT;dep[1].srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;dep[1].dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
        auto ri=vkinfo<VkRenderPassCreateInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);ri.attachmentCount=2;ri.pAttachments=attachments;ri.subpassCount=1;ri.pSubpasses=&sub;ri.dependencyCount=2;ri.pDependencies=dep;
        if(vkCreateRenderPass(device,&ri,nullptr,&pass)!=VK_SUCCESS)return false;
        VkImageView views[]={color.view,depth.view};auto fi=vkinfo<VkFramebufferCreateInfo>(VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO);fi.renderPass=pass;fi.attachmentCount=2;fi.pAttachments=views;fi.width=w;fi.height=h;fi.layers=1;
        if(vkCreateFramebuffer(device,&fi,nullptr,&framebuffer)!=VK_SUCCESS)return false;
        auto li=vkinfo<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        if(tw){
            if(tw>properties.limits.maxImageDimension2D||th>properties.limits.maxImageDimension2D)return false;
            if(!buffer(upload,VkDeviceSize(tw)*th*4,VK_BUFFER_USAGE_TRANSFER_SRC_BIT)||
               !image(texture,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT,tw,th))return false;
            VkDescriptorSetLayoutBinding bindings[2]{};
            bindings[0].binding=0;bindings[0].descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;bindings[0].descriptorCount=1;bindings[0].stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT;
            bindings[1].binding=1;bindings[1].descriptorType=VK_DESCRIPTOR_TYPE_SAMPLER;bindings[1].descriptorCount=1;bindings[1].stageFlags=VK_SHADER_STAGE_FRAGMENT_BIT;
            auto dl=vkinfo<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);dl.bindingCount=2;dl.pBindings=bindings;
            if(vkCreateDescriptorSetLayout(device,&dl,nullptr,&textureLayout)!=VK_SUCCESS)return false;
            VkDescriptorPoolSize sizes[2]={{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1},{VK_DESCRIPTOR_TYPE_SAMPLER,1}};
            auto dp=vkinfo<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);dp.maxSets=1;dp.poolSizeCount=2;dp.pPoolSizes=sizes;
            if(vkCreateDescriptorPool(device,&dp,nullptr,&descriptorPool)!=VK_SUCCESS)return false;
            auto da=vkinfo<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);da.descriptorPool=descriptorPool;da.descriptorSetCount=1;da.pSetLayouts=&textureLayout;
            if(vkAllocateDescriptorSets(device,&da,&descriptor)!=VK_SUCCESS)return false;
            auto si=vkinfo<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);si.magFilter=VK_FILTER_NEAREST;si.minFilter=VK_FILTER_NEAREST;si.mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST;si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;si.maxLod=0;
            if(vkCreateSampler(device,&si,nullptr,&sampler)!=VK_SUCCESS)return false;
            VkDescriptorImageInfo images[2]{};images[0].imageView=texture.view;images[0].imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;images[1].sampler=sampler;
            VkWriteDescriptorSet writes[2]={vkinfo<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET),vkinfo<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET)};
            for(uint32_t i=0;i<2;i++){writes[i].dstSet=descriptor;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=bindings[i].descriptorType;writes[i].pImageInfo=&images[i];}
            vkUpdateDescriptorSets(device,2,writes,0,nullptr);
            li.setLayoutCount=1;li.pSetLayouts=&textureLayout;
        }
        if(vkCreatePipelineLayout(device,&li,nullptr,&layout)!=VK_SUCCESS||!pipeline(vs,fa,pipelines[0])||!pipeline(vs,fb,pipelines[1]))return false;
        auto pi=vkinfo<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);pi.queueFamilyIndex=family;pi.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        if(vkCreateCommandPool(device,&pi,nullptr,&pool)!=VK_SUCCESS)return false;
        auto ca=vkinfo<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);ca.commandPool=pool;ca.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ca.commandBufferCount=1;
        if(vkAllocateCommandBuffers(device,&ca,&cmd)!=VK_SUCCESS)return false;
        auto f=vkinfo<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
        return vkCreateFence(device,&f,nullptr,&fence)==VK_SUCCESS;
    }
    int64_t draw(const double* input,uint32_t n,uint32_t split,uint32_t* pixels,const uint32_t* tex=nullptr,const double* offsets=nullptr,uint32_t instanceCount=1){
        if(failed)return -4;
        auto* mapped=static_cast<float*>(vertices.map);
        for(uint64_t i=0;i<uint64_t(n)*(tw?6:4);i++){
            if(!std::isfinite(input[i])||std::abs(input[i])>1e12)return -1;
            mapped[i]=static_cast<float>(input[i]);
        }
        if(instanceCap){
            if(!offsets||!instanceCount||instanceCount>instanceCap)return -1;
            auto* data=static_cast<float*>(instances.map);
            for(uint64_t i=0;i<uint64_t(instanceCount)*4;i++){if(!std::isfinite(offsets[i])||std::abs(offsets[i])>1e12)return -1;data[i]=static_cast<float>(offsets[i]);}
        }
        bool uploadNeeded=false;
        if(tw){
            if(!tex)return -1;
            auto* rgba=static_cast<uint8_t*>(upload.map);
            uploadNeeded=!textureReady;
            for(uint64_t i=0;i<uint64_t(tw)*th;i++){
                uint32_t c=tex[i];uint8_t r=uint8_t(c>>16),g=uint8_t(c>>8),b=uint8_t(c),a=uint8_t(c>>24);
                if(!uploadNeeded&&(rgba[4*i]!=r||rgba[4*i+1]!=g||rgba[4*i+2]!=b||rgba[4*i+3]!=a))uploadNeeded=true;
                rgba[4*i]=r;rgba[4*i+1]=g;rgba[4*i+2]=b;rgba[4*i+3]=a;
            }
            if(uploadNeeded)textureReady=false;
        }
#ifdef NOQERI_VULKAN_WINDOW
        uint32_t swapIndex=0;
        if(swapchain){
            if(!pump())return -6;
            auto status=vkAcquireNextImageKHR(device,swapchain,UINT64_MAX,acquired,VK_NULL_HANDLE,&swapIndex);
            if(status==VK_ERROR_OUT_OF_DATE_KHR){
                if(vkDeviceWaitIdle(device)!=VK_SUCCESS||!createSwapchain()){failed=true;return -4;}
                status=vkAcquireNextImageKHR(device,swapchain,UINT64_MAX,acquired,VK_NULL_HANDLE,&swapIndex);
            }
            if(status!=VK_SUCCESS&&status!=VK_SUBOPTIMAL_KHR){failed=true;return -4;}
        }
#endif
        if(vkResetFences(device,1,&fence)!=VK_SUCCESS||vkResetCommandBuffer(cmd,0)!=VK_SUCCESS){failed=true;return -4;}
        auto begin=vkinfo<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if(vkBeginCommandBuffer(cmd,&begin)!=VK_SUCCESS){failed=true;return -4;}
        if(uploadNeeded){
            auto b=vkinfo<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
            b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.image=texture.handle;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
            VkBufferImageCopy tc{};tc.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};tc.imageExtent={tw,th,1};
            vkCmdCopyBufferToImage(cmd,upload.handle,texture.handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&tc);
            b.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,1,&b);
        }
        VkClearValue clear[2]{};clear[0].color.float32[3]=1;clear[1].depthStencil.depth=1;
        auto rp=vkinfo<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);rp.renderPass=pass;rp.framebuffer=framebuffer;rp.renderArea={{0,0},{width,height}};rp.clearValueCount=2;rp.pClearValues=clear;
        vkCmdBeginRenderPass(cmd,&rp,VK_SUBPASS_CONTENTS_INLINE);
        VkDeviceSize offset=0;vkCmdBindVertexBuffers(cmd,0,1,&vertices.handle,&offset);
        if(instanceCap)vkCmdBindVertexBuffers(cmd,1,1,&instances.handle,&offset);
        if(tw)vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,1,&descriptor,0,nullptr);
        if(split){vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelines[0]);vkCmdDraw(cmd,split,instanceCount,0,0);}
        if(n>split){vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelines[1]);vkCmdDraw(cmd,n-split,instanceCount,split,0);}
        vkCmdEndRenderPass(cmd);
#ifdef NOQERI_VULKAN_WINDOW
        if(swapchain){
            auto b=vkinfo<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
            b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.image=swapImages[swapIndex];b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
            VkImageBlit blit{};blit.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};blit.dstSubresource=blit.srcSubresource;blit.srcOffsets[1]={int32_t(width),int32_t(height),1};blit.dstOffsets[1]={int32_t(swapExtent.width),int32_t(swapExtent.height),1};
            vkCmdBlitImage(cmd,color.handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,swapImages[swapIndex],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_NEAREST);
            b.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.newLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=0;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&b);
        }
#endif
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={width,height,1};
        vkCmdCopyImageToBuffer(cmd,color.handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.handle,1,&copy);
        auto barrier=vkinfo<VkBufferMemoryBarrier>(VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER);barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;barrier.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;barrier.buffer=readback.handle;barrier.size=VK_WHOLE_SIZE;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&barrier,0,nullptr);
        if(vkEndCommandBuffer(cmd)!=VK_SUCCESS){failed=true;return -4;}
        auto submit=vkinfo<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
#ifdef NOQERI_VULKAN_WINDOW
        VkPipelineStageFlags stage=VK_PIPELINE_STAGE_TRANSFER_BIT;
        if(swapchain){submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&acquired;submit.pWaitDstStageMask=&stage;submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&finished;}
#endif
        if(vkQueueSubmit(queue,1,&submit,fence)!=VK_SUCCESS||vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX)!=VK_SUCCESS){failed=true;return -4;}
#ifdef NOQERI_VULKAN_WINDOW
        if(swapchain){
            auto pi=vkinfo<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);pi.waitSemaphoreCount=1;pi.pWaitSemaphores=&finished;pi.swapchainCount=1;pi.pSwapchains=&swapchain;pi.pImageIndices=&swapIndex;
            auto status=vkQueuePresentKHR(queue,&pi);
            if(vkQueueWaitIdle(queue)!=VK_SUCCESS){failed=true;return -4;}
            if(status==VK_ERROR_OUT_OF_DATE_KHR||status==VK_SUBOPTIMAL_KHR){
                // A failed present may leave the semaphore signaled; replace it.
                vkDestroySemaphore(device,finished,nullptr);finished=VK_NULL_HANDLE;
                auto si=vkinfo<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
                if(!createSwapchain()||vkCreateSemaphore(device,&si,nullptr,&finished)!=VK_SUCCESS){failed=true;return -4;}
                return -7;
            }
            if(status!=VK_SUCCESS){failed=true;return -4;}
        }
#endif
        if(uploadNeeded){textureReady=true;++textureUploads;}
        const auto* rgba=static_cast<const uint8_t*>(readback.map);
        for(uint64_t i=0;i<uint64_t(width)*height;i++)pixels[i]=(uint32_t(rgba[4*i+3])<<24)|(uint32_t(rgba[4*i])<<16)|(uint32_t(rgba[4*i+1])<<8)|rgba[4*i+2];
        return 0;
    }
};
std::mutex guard;std::unordered_map<int64_t,std::unique_ptr<Render>> renders;int64_t nextId=1;
}
extern "C" int64_t nq_vk_open(uint64_t w,uint64_t h,uint64_t cap,uint64_t vs,uint64_t fa,uint64_t fb){
    if(!w||!h||w>4096||h>4096||cap<3||cap>1000000||!vs||!fa||!fb)return -1;
    try{
        auto r=std::make_unique<Render>();
        if(!r->open(uint32_t(w),uint32_t(h),uint32_t(cap),reinterpret_cast<const char*>(uintptr_t(vs)),reinterpret_cast<const char*>(uintptr_t(fa)),reinterpret_cast<const char*>(uintptr_t(fb))))return -2;
        std::lock_guard<std::mutex> lock(guard);if(nextId==INT64_MAX)return -3;
        const auto id=nextId++;renders.emplace(id,std::move(r));return id;
    }catch(...){return -3;}
}
extern "C" int64_t nq_vk_draw(int64_t id,const double* input,uint64_t n,uint64_t split,uint32_t* pixels,uint64_t capacity){
    std::lock_guard<std::mutex> lock(guard);auto it=renders.find(id);if(it==renders.end())return -1;
    auto& r=*it->second;if(r.tw||r.instanceCap||!input||!pixels||n>r.maxVertices||n%3||split>n||split%3||capacity<uint64_t(r.width)*r.height)return -1;
    return r.draw(input,uint32_t(n),uint32_t(split),pixels);
}
extern "C" int64_t nq_vk_device_type(int64_t id){std::lock_guard<std::mutex> lock(guard);auto it=renders.find(id);return it==renders.end()?-1:int64_t(it->second->properties.deviceType);}
extern "C" int64_t nq_vk_close(int64_t id){std::lock_guard<std::mutex> lock(guard);return renders.erase(id)?0:-1;}

extern "C" int64_t nq_vk_texture_open(uint64_t w,uint64_t h,uint64_t cap,uint64_t tw,uint64_t th,uint64_t vs,uint64_t fs){
    if(!w||!h||w>4096||h>4096||cap<3||cap>1000000||!tw||!th||tw>4096||th>4096||!vs||!fs)return -1;
    try {
        auto r=std::make_unique<Render>();
        const auto* vertex=reinterpret_cast<const char*>(uintptr_t(vs));
        const auto* fragment=reinterpret_cast<const char*>(uintptr_t(fs));
        if(!r->open(uint32_t(w),uint32_t(h),uint32_t(cap),vertex,fragment,fragment,uint32_t(tw),uint32_t(th)))return -2;
        std::lock_guard<std::mutex> lock(guard);if(nextId==INT64_MAX)return -3;
        auto id=nextId++;renders.emplace(id,std::move(r));return id;
    }catch(...){return -3;}
}
extern "C" int64_t nq_vk_texture_draw(int64_t id,const double* input,uint64_t n,const uint32_t* tex,uint64_t tc,uint32_t* pixels,uint64_t capacity){
    std::lock_guard<std::mutex> lock(guard);auto it=renders.find(id);if(it==renders.end())return -1;
    auto& r=*it->second;
    if(!r.tw||!input||!tex||!pixels||n>r.maxVertices||n%3||tc<uint64_t(r.tw)*r.th||capacity<uint64_t(r.width)*r.height)return -1;
    return r.draw(input,uint32_t(n),uint32_t(n),pixels,tex);
}

extern "C" int64_t nq_vk_instance_open(uint64_t w,uint64_t h,uint64_t cap,uint64_t ic,uint64_t vs,uint64_t fs){
    if(!w||!h||w>4096||h>4096||cap<3||cap>1000000||!ic||ic>1000000||!vs||!fs)return -1;
    try{
        auto r=std::make_unique<Render>();
        const auto* v=reinterpret_cast<const char*>(uintptr_t(vs));const auto* f=reinterpret_cast<const char*>(uintptr_t(fs));
        if(!r->open(uint32_t(w),uint32_t(h),uint32_t(cap),v,f,f,0,0,uint32_t(ic)))return -2;
        std::lock_guard<std::mutex> lock(guard);if(nextId==INT64_MAX)return -3;
        auto id=nextId++;renders.emplace(id,std::move(r));return id;
    }catch(...){return -3;}
}
extern "C" int64_t nq_vk_instance_draw(int64_t id,const double* input,uint64_t n,const double* offsets,uint64_t ic,uint32_t* pixels,uint64_t capacity){
    std::lock_guard<std::mutex> lock(guard);auto it=renders.find(id);if(it==renders.end())return -1;auto& r=*it->second;
    if(!r.instanceCap||!input||!offsets||!pixels||n>r.maxVertices||n%3||!ic||ic>r.instanceCap||capacity<uint64_t(r.width)*r.height)return -1;
    return r.draw(input,uint32_t(n),uint32_t(n),pixels,nullptr,offsets,uint32_t(ic));
}

namespace {
// Short-lived compute pipeline and storage buffers. Destruction follows a
// joined submission; no mapping is exposed to Noqeri callers.
struct ComputeJob {
    Render& r;
    Buffer input,output;
    VkDescriptorSetLayout bindings=VK_NULL_HANDLE;
    VkDescriptorPool descriptors=VK_NULL_HANDLE;
    VkPipelineLayout layout=VK_NULL_HANDLE;
    VkShaderModule shader=VK_NULL_HANDLE;
    VkPipeline pipeline=VK_NULL_HANDLE;
    explicit ComputeJob(Render& render):r(render){}
    ~ComputeJob(){
        if(pipeline)vkDestroyPipeline(r.device,pipeline,nullptr);
        if(shader)vkDestroyShaderModule(r.device,shader,nullptr);
        if(layout)vkDestroyPipelineLayout(r.device,layout,nullptr);
        if(descriptors)vkDestroyDescriptorPool(r.device,descriptors,nullptr);
        if(bindings)vkDestroyDescriptorSetLayout(r.device,bindings,nullptr);
        for(auto* b:{&input,&output}){
            if(b->map)vkUnmapMemory(r.device,b->memory);
            if(b->handle)vkDestroyBuffer(r.device,b->handle,nullptr);
            if(b->memory)vkFreeMemory(r.device,b->memory,nullptr);
        }
    }
    int64_t run(const char* path,const double* values,uint32_t n,double* result){
        if(r.failed)return -4;
        uint32_t count=0;vkGetPhysicalDeviceQueueFamilyProperties(r.physical,&count,nullptr);
        std::vector<VkQueueFamilyProperties> qs(count);vkGetPhysicalDeviceQueueFamilyProperties(r.physical,&count,qs.data());
        uint32_t groups=(n+63)/64;VkDeviceSize bytes=VkDeviceSize(n)*16;
        if(!(qs[r.family].queueFlags&VK_QUEUE_COMPUTE_BIT)||groups>r.properties.limits.maxComputeWorkGroupCount[0]||r.properties.limits.maxComputeWorkGroupInvocations<64||r.properties.limits.maxComputeWorkGroupSize[0]<64||bytes>r.properties.limits.maxStorageBufferRange)return -2;
        if(!r.buffer(input,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)||!r.buffer(output,bytes,VK_BUFFER_USAGE_STORAGE_BUFFER_BIT))return -3;
        auto* data=static_cast<float*>(input.map);
        for(uint64_t i=0;i<uint64_t(n)*4;i++){if(!std::isfinite(values[i])||std::abs(values[i])>1e12)return -1;data[i]=static_cast<float>(values[i]);}
        VkDescriptorSetLayoutBinding bs[2]{};
        for(uint32_t i=0;i<2;i++){bs[i].binding=i;bs[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;bs[i].descriptorCount=1;bs[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;}
        auto bi=vkinfo<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);bi.bindingCount=2;bi.pBindings=bs;
        if(vkCreateDescriptorSetLayout(r.device,&bi,nullptr,&bindings)!=VK_SUCCESS)return -3;
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
        auto pool=vkinfo<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);pool.maxSets=1;pool.poolSizeCount=1;pool.pPoolSizes=&size;
        if(vkCreateDescriptorPool(r.device,&pool,nullptr,&descriptors)!=VK_SUCCESS)return -3;
        auto alloc=vkinfo<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);alloc.descriptorPool=descriptors;alloc.descriptorSetCount=1;alloc.pSetLayouts=&bindings;
        VkDescriptorSet set=VK_NULL_HANDLE;if(vkAllocateDescriptorSets(r.device,&alloc,&set)!=VK_SUCCESS)return -3;
        VkDescriptorBufferInfo infos[2]={{input.handle,0,bytes},{output.handle,0,bytes}};
        VkWriteDescriptorSet writes[2]={vkinfo<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET),vkinfo<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET)};
        for(uint32_t i=0;i<2;i++){writes[i].dstSet=set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;writes[i].pBufferInfo=&infos[i];}
        vkUpdateDescriptorSets(r.device,2,writes,0,nullptr);
        auto li=vkinfo<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);li.setLayoutCount=1;li.pSetLayouts=&bindings;
        if(vkCreatePipelineLayout(r.device,&li,nullptr,&layout)!=VK_SUCCESS)return -3;
        shader=r.shader(path);if(!shader)return -3;
        auto pi=vkinfo<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);pi.layout=layout;pi.stage=vkinfo<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);pi.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;pi.stage.module=shader;pi.stage.pName="main";
        if(vkCreateComputePipelines(r.device,VK_NULL_HANDLE,1,&pi,nullptr,&pipeline)!=VK_SUCCESS)return -3;
        if(vkResetFences(r.device,1,&r.fence)!=VK_SUCCESS||vkResetCommandBuffer(r.cmd,0)!=VK_SUCCESS){r.failed=true;return -4;}
        auto begin=vkinfo<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if(vkBeginCommandBuffer(r.cmd,&begin)!=VK_SUCCESS){r.failed=true;return -4;}
        vkCmdBindPipeline(r.cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(r.cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,nullptr);
        vkCmdDispatch(r.cmd,groups,1,1);
        auto barrier=vkinfo<VkBufferMemoryBarrier>(VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER);barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;barrier.buffer=output.handle;barrier.size=bytes;
        vkCmdPipelineBarrier(r.cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&barrier,0,nullptr);
        if(vkEndCommandBuffer(r.cmd)!=VK_SUCCESS){r.failed=true;return -4;}
        auto submit=vkinfo<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);submit.commandBufferCount=1;submit.pCommandBuffers=&r.cmd;
        if(vkQueueSubmit(r.queue,1,&submit,r.fence)!=VK_SUCCESS||vkWaitForFences(r.device,1,&r.fence,VK_TRUE,UINT64_MAX)!=VK_SUCCESS){r.failed=true;vkDeviceWaitIdle(r.device);return -4;}
        const auto* out=static_cast<const float*>(output.map);
        for(uint64_t i=0;i<uint64_t(n)*4;i++)if(!std::isfinite(out[i]))return -5;
        for(uint64_t i=0;i<uint64_t(n)*4;i++)result[i]=out[i];
        return 0;
    }
};
}
extern "C" int64_t nq_vk_compute_vec4(int64_t id,uint64_t shader_path,const double* input,uint64_t n,double* output){
    if(!shader_path||!input||!output||!n||n>1000000)return -1;
    try{
        std::lock_guard<std::mutex> lock(guard);auto it=renders.find(id);if(it==renders.end())return -1;
        ComputeJob job(*it->second);return job.run(reinterpret_cast<const char*>(uintptr_t(shader_path)),input,uint32_t(n),output);
    }catch(...){return -3;}
}
extern "C" uint64_t nq_vk_clock_ns(){
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

extern "C" int64_t nq_vk_window_open(uint64_t w,uint64_t h,uint64_t cap,uint64_t vs,uint64_t fa,uint64_t fb,uint64_t title){
    if(!w||!h||w>4096||h>4096||cap<3||cap>1000000||!vs||!fa||!fb||!title)return -1;
    try{
        auto r=std::make_unique<Render>();
        const auto* v=reinterpret_cast<const char*>(uintptr_t(vs));
        const auto* a=reinterpret_cast<const char*>(uintptr_t(fa));
        const auto* b=reinterpret_cast<const char*>(uintptr_t(fb));
        if(!r->open(uint32_t(w),uint32_t(h),uint32_t(cap),v,a,b,0,0,0,reinterpret_cast<const char*>(uintptr_t(title))))return -2;
        std::lock_guard<std::mutex> lock(guard);if(nextId==INT64_MAX)return -3;
        auto id=nextId++;renders.emplace(id,std::move(r));return id;
    }catch(...){return -3;}
}

extern "C" int64_t nq_vk_memory_bytes(int64_t id){
    std::lock_guard<std::mutex> lock(guard);auto it=renders.find(id);if(it==renders.end())return -1;
    const auto& r=*it->second;
    return int64_t(r.vertices.bytes+r.readback.bytes+r.upload.bytes+r.instances.bytes+r.color.bytes+r.depth.bytes+r.texture.bytes);
}
extern "C" int64_t nq_vk_texture_uploads(int64_t id){
    std::lock_guard<std::mutex> lock(guard);auto it=renders.find(id);if(it==renders.end()||!it->second->tw)return -1;
    return int64_t(it->second->textureUploads);
}
