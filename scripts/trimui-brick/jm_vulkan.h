/* SPDX-License-Identifier: GPL-3.0-or-later
 * Minimal downstream Vulkan Libretro host: one synchronous presentation slot.
 */
#include <pthread.h>
static const struct retro_hw_render_context_negotiation_interface_vulkan *vk_negotiation;
static struct retro_hw_render_interface_vulkan vk_iface;
static struct retro_vulkan_context vk_ctx;
static PFN_vkGetInstanceProcAddr vk_gipa;
static PFN_vkGetDeviceProcAddr vk_gdpa;
static VkInstance vk_instance;
static VkSurfaceKHR vk_surface;
static VkSwapchainKHR vk_swap;
static VkCommandPool vk_pool;
static VkCommandBuffer vk_cmd;
static VkSemaphore vk_acquire,vk_ready;
static VkImage *vk_images;
static bool *vk_seen;
static uint32_t vk_count;
static VkExtent2D vk_extent;
static struct retro_vulkan_image vk_source;
static VkSemaphore vk_waits[16],vk_signal;
static uint32_t vk_wait_count;
static bool vk_has_image;
static pthread_mutex_t vk_mutex=PTHREAD_MUTEX_INITIALIZER;
#define VK_I(name) PFN_##name name=(PFN_##name)vk_gipa(vk_instance,#name)
#define VK_D(name) PFN_##name name=(PFN_##name)vk_gdpa(vk_ctx.device,#name)
#define VK_OK(expr) do{VkResult result=(expr);if(result!=VK_SUCCESS){fprintf(stderr,"Vulkan %s: %d\n",#expr,result);return false;}}while(0)
static void jm_vk_lock(void *h){(void)h;pthread_mutex_lock(&vk_mutex);}
static void jm_vk_unlock(void *h){(void)h;pthread_mutex_unlock(&vk_mutex);}
static uint32_t jm_vk_index(void *h){(void)h;return 0;}
static uint32_t jm_vk_mask(void *h){(void)h;return 1;}
static void jm_vk_wait(void *h){(void)h;/* synchronous presentation completes before callback returns */}
static void jm_vk_set_image(void *h,const struct retro_vulkan_image *img,uint32_t count,const VkSemaphore *sems,uint32_t family){
    (void)h;vk_has_image=false;
    if(!img||count>16||(family!=VK_QUEUE_FAMILY_IGNORED&&family!=vk_ctx.queue_family_index)){failed=true;stopped=1;return;}
    vk_source=*img;vk_wait_count=count;if(count)memcpy(vk_waits,sems,count*sizeof(*sems));vk_has_image=true;
}
static void jm_vk_signal(void *h,VkSemaphore semaphore){(void)h;vk_signal=semaphore;}
static bool jm_vk_init(void){
    if(!vk_negotiation||!vk_negotiation->create_device){fprintf(stderr,"Azahar Vulkan device negotiation missing\n");return false;}
    vk_gipa=(PFN_vkGetInstanceProcAddr)p_SDL_Vulkan_GetVkGetInstanceProcAddr();
    if(!vk_gipa){fprintf(stderr,"SDL Vulkan loader unavailable\n");return false;}
    unsigned ext_count=0;
    if(!p_SDL_Vulkan_GetInstanceExtensions(window,&ext_count,NULL)||!ext_count)return false;
    const char **exts=calloc(ext_count,sizeof(*exts));if(!exts)return false;
    if(!p_SDL_Vulkan_GetInstanceExtensions(window,&ext_count,exts)){free(exts);return false;}
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.pApplicationName="Azahar JM",.apiVersion=VK_API_VERSION_1_1};
    const VkApplicationInfo *core_app=vk_negotiation->get_application_info?vk_negotiation->get_application_info():NULL;
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=core_app?core_app:&app,.enabledExtensionCount=ext_count,.ppEnabledExtensionNames=exts};
    VK_I(vkCreateInstance);VkResult result=vkCreateInstance(&ci,NULL,&vk_instance);free(exts);
    if(result!=VK_SUCCESS){fprintf(stderr,"vkCreateInstance: %d\n",result);return false;}
    if(!p_SDL_Vulkan_CreateSurface(window,vk_instance,&vk_surface)){fprintf(stderr,"SDL Vulkan surface: %s\n",p_SDL_GetError());return false;}
    VK_I(vkEnumeratePhysicalDevices);VK_I(vkGetPhysicalDeviceSurfaceSupportKHR);
    VK_I(vkGetPhysicalDeviceQueueFamilyProperties);VK_I(vkGetPhysicalDeviceProperties);
    uint32_t n=0;VK_OK(vkEnumeratePhysicalDevices(vk_instance,&n,NULL));
    if(!n)return false;VkPhysicalDevice *gpus=calloc(n,sizeof(*gpus));if(!gpus)return false;
    result=vkEnumeratePhysicalDevices(vk_instance,&n,gpus);if(result!=VK_SUCCESS){free(gpus);return false;}
    const char *required[]={VK_KHR_SWAPCHAIN_EXTENSION_NAME};VkPhysicalDeviceFeatures features={0};
    for(uint32_t i=0;i<n&&!vk_ctx.device;i++){
        VkPhysicalDeviceProperties props;vkGetPhysicalDeviceProperties(gpus[i],&props);
        if(props.apiVersion<VK_API_VERSION_1_1 || props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU)continue;
        uint32_t qn=0;vkGetPhysicalDeviceQueueFamilyProperties(gpus[i],&qn,NULL);
        VkQueueFamilyProperties *qs=calloc(qn,sizeof(*qs));if(!qs)continue;
        vkGetPhysicalDeviceQueueFamilyProperties(gpus[i],&qn,qs);
        bool supported=false;
        for(uint32_t q=0;q<qn;q++)if(qs[q].queueFlags&VK_QUEUE_GRAPHICS_BIT){
            VkBool32 present=0;vkGetPhysicalDeviceSurfaceSupportKHR(gpus[i],q,vk_surface,&present);
            supported=present&&(qs[q].queueFlags&VK_QUEUE_COMPUTE_BIT);break;
        }
        free(qs);if(!supported)continue;
        if(vk_negotiation->create_device(&vk_ctx,vk_instance,gpus[i],vk_surface,vk_gipa,required,1,NULL,0,&features)){
            fprintf(stderr,"Vulkan GPU: %s\n",props.deviceName);break;
        }
    }
    free(gpus);if(!vk_ctx.device){fprintf(stderr,"No compatible Vulkan graphics/present device\n");return false;}
    vk_gdpa=(PFN_vkGetDeviceProcAddr)vk_gipa(vk_instance,"vkGetDeviceProcAddr");
    VK_I(vkGetPhysicalDeviceSurfaceCapabilitiesKHR);VK_I(vkGetPhysicalDeviceSurfaceFormatsKHR);VK_I(vkGetPhysicalDeviceFormatProperties);
    VkSurfaceCapabilitiesKHR caps;VK_OK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(vk_ctx.gpu,vk_surface,&caps));
    if(!(caps.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_DST_BIT)){fprintf(stderr,"Vulkan swapchain does not support transfer destination\n");return false;}
    uint32_t nf=0;VK_OK(vkGetPhysicalDeviceSurfaceFormatsKHR(vk_ctx.gpu,vk_surface,&nf,NULL));if(!nf)return false;
    VkSurfaceFormatKHR *formats=calloc(nf,sizeof(*formats));if(!formats)return false;
    result=vkGetPhysicalDeviceSurfaceFormatsKHR(vk_ctx.gpu,vk_surface,&nf,formats);if(result!=VK_SUCCESS){free(formats);return false;}
    VkSurfaceFormatKHR format=formats[0];bool found=false;
    for(uint32_t i=0;i<nf;i++){
        VkFormat candidate=formats[i].format==VK_FORMAT_UNDEFINED?VK_FORMAT_R8G8B8A8_UNORM:formats[i].format;
        if(candidate!=VK_FORMAT_R8G8B8A8_UNORM&&candidate!=VK_FORMAT_B8G8R8A8_UNORM)continue;
        VkFormatProperties fp;vkGetPhysicalDeviceFormatProperties(vk_ctx.gpu,candidate,&fp);
        if(fp.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT){format=formats[i];format.format=candidate;found=true;break;}
    }
    free(formats);if(!found){fprintf(stderr,"No supported Vulkan blit swapchain format\n");return false;}
    VkFormatProperties src;vkGetPhysicalDeviceFormatProperties(vk_ctx.gpu,VK_FORMAT_R8G8B8A8_UNORM,&src);
    if(!(src.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT))return false;
    vk_extent=caps.currentExtent;
    if(vk_extent.width==UINT32_MAX){
        int w,h;p_SDL_GetWindowSize(window,&w,&h);
        vk_extent.width=w;vk_extent.height=h;
        if(vk_extent.width<caps.minImageExtent.width)vk_extent.width=caps.minImageExtent.width;
        if(vk_extent.height<caps.minImageExtent.height)vk_extent.height=caps.minImageExtent.height;
        if(vk_extent.width>caps.maxImageExtent.width)vk_extent.width=caps.maxImageExtent.width;
        if(vk_extent.height>caps.maxImageExtent.height)vk_extent.height=caps.maxImageExtent.height;
    }
    uint32_t images=caps.minImageCount+1;if(caps.maxImageCount&&images>caps.maxImageCount)images=caps.maxImageCount;
    VkCompositeAlphaFlagBitsKHR alpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if(!(caps.supportedCompositeAlpha&alpha))alpha=(VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha&(~caps.supportedCompositeAlpha+1));
    VkSwapchainCreateInfoKHR sc={.sType=VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,.surface=vk_surface,.minImageCount=images,.imageFormat=format.format,.imageColorSpace=format.colorSpace,.imageExtent=vk_extent,.imageArrayLayers=1,.imageUsage=VK_IMAGE_USAGE_TRANSFER_DST_BIT,.imageSharingMode=VK_SHARING_MODE_EXCLUSIVE,.preTransform=caps.currentTransform,.compositeAlpha=alpha,.presentMode=VK_PRESENT_MODE_FIFO_KHR,.clipped=VK_TRUE};
    VK_D(vkCreateSwapchainKHR);VK_D(vkGetSwapchainImagesKHR);VK_D(vkCreateCommandPool);VK_D(vkAllocateCommandBuffers);VK_D(vkCreateSemaphore);
    VK_OK(vkCreateSwapchainKHR(vk_ctx.device,&sc,NULL,&vk_swap));
    VK_OK(vkGetSwapchainImagesKHR(vk_ctx.device,vk_swap,&vk_count,NULL));
    vk_images=calloc(vk_count,sizeof(*vk_images));vk_seen=calloc(vk_count,sizeof(*vk_seen));
    if(!vk_images||!vk_seen)return false;
    VK_OK(vkGetSwapchainImagesKHR(vk_ctx.device,vk_swap,&vk_count,vk_images));
    VkCommandPoolCreateInfo pool={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,.queueFamilyIndex=vk_ctx.queue_family_index};
    VK_OK(vkCreateCommandPool(vk_ctx.device,&pool,NULL,&vk_pool));
    VkCommandBufferAllocateInfo alloc={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=vk_pool,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY,.commandBufferCount=1};
    VK_OK(vkAllocateCommandBuffers(vk_ctx.device,&alloc,&vk_cmd));
    VkSemaphoreCreateInfo sem={.sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VK_OK(vkCreateSemaphore(vk_ctx.device,&sem,NULL,&vk_acquire));VK_OK(vkCreateSemaphore(vk_ctx.device,&sem,NULL,&vk_ready));
    vk_iface=(struct retro_hw_render_interface_vulkan){
        .interface_type=RETRO_HW_RENDER_INTERFACE_VULKAN,.interface_version=RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION,
        .handle=&vk_iface,.instance=vk_instance,.gpu=vk_ctx.gpu,.device=vk_ctx.device,.get_device_proc_addr=vk_gdpa,.get_instance_proc_addr=vk_gipa,
        .queue=vk_ctx.queue,.queue_index=vk_ctx.queue_family_index,.set_image=jm_vk_set_image,.get_sync_index=jm_vk_index,.get_sync_index_mask=jm_vk_mask,.wait_sync_index=jm_vk_wait,.lock_queue=jm_vk_lock,.unlock_queue=jm_vk_unlock,.set_signal_semaphore=jm_vk_signal};
    return true;
}
static bool jm_vk_present_locked(unsigned w,unsigned h){
    if(!vk_has_image||!vk_source.create_info.image||!w||!h)return false;
    VK_D(vkAcquireNextImageKHR);VK_D(vkResetCommandBuffer);VK_D(vkBeginCommandBuffer);VK_D(vkEndCommandBuffer);
    VK_D(vkCmdPipelineBarrier);VK_D(vkCmdBlitImage);VK_D(vkCmdClearColorImage);VK_D(vkQueueSubmit);VK_D(vkQueuePresentKHR);VK_D(vkQueueWaitIdle);
    uint32_t i=0;VkResult result=vkAcquireNextImageKHR(vk_ctx.device,vk_swap,UINT64_MAX,vk_acquire,VK_NULL_HANDLE,&i);
    if(result!=VK_SUCCESS&&result!=VK_SUBOPTIMAL_KHR){fprintf(stderr,"Vulkan acquire: %d\n",result);return false;}
    VK_OK(vkResetCommandBuffer(vk_cmd,0));
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK_OK(vkBeginCommandBuffer(vk_cmd,&begin));
    VkImageSubresourceRange range={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    VkImageMemoryBarrier b[2]={
        {.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT,.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT,.oldLayout=vk_source.image_layout,.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.image=vk_source.create_info.image,.subresourceRange=range},
        {.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.oldLayout=vk_seen[i]?VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:VK_IMAGE_LAYOUT_UNDEFINED,.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.image=vk_images[i],.subresourceRange=range}};
    vkCmdPipelineBarrier(vk_cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,2,b);
    VkClearColorValue black={{0,0,0,1}};vkCmdClearColorImage(vk_cmd,vk_images[i],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&black,1,&range);
    VkImageMemoryBarrier clear=b[1];clear.oldLayout=clear.newLayout;clear.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(vk_cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,1,&clear);
    uint32_t dw=vk_extent.width,dh=(uint32_t)((uint64_t)dw*h/w);if(dh>vk_extent.height){dh=vk_extent.height;dw=(uint32_t)((uint64_t)dh*w/h);}
    int32_t x=(int32_t)(vk_extent.width-dw)/2,y=(int32_t)(vk_extent.height-dh)/2;
    VkImageBlit blit={.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.srcOffsets={{0,0,0},{(int32_t)w,(int32_t)h,1}},.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.dstOffsets={{x,y,0},{x+(int32_t)dw,y+(int32_t)dh,1}}};
    vkCmdBlitImage(vk_cmd,b[0].image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,b[1].image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_NEAREST);
    b[0].oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;b[0].newLayout=vk_source.image_layout;b[0].srcAccessMask=VK_ACCESS_TRANSFER_READ_BIT;b[0].dstAccessMask=VK_ACCESS_MEMORY_READ_BIT;
    b[1].oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b[1].newLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;b[1].srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b[1].dstAccessMask=0;
    vkCmdPipelineBarrier(vk_cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,NULL,0,NULL,2,b);
    VK_OK(vkEndCommandBuffer(vk_cmd));
    VkSemaphore waits[17]={vk_acquire},signals[2]={vk_ready,vk_signal};VkPipelineStageFlags stages[17];
    for(uint32_t j=0;j<=vk_wait_count;j++)stages[j]=VK_PIPELINE_STAGE_TRANSFER_BIT;
    if(vk_wait_count)memcpy(waits+1,vk_waits,vk_wait_count*sizeof(*waits));
    VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.waitSemaphoreCount=vk_wait_count+1,.pWaitSemaphores=waits,.pWaitDstStageMask=stages,.commandBufferCount=1,.pCommandBuffers=&vk_cmd,.signalSemaphoreCount=vk_signal?2:1,.pSignalSemaphores=signals};
    VK_OK(vkQueueSubmit(vk_ctx.queue,1,&submit,VK_NULL_HANDLE));
    vk_wait_count=0;vk_signal=VK_NULL_HANDLE;vk_seen[i]=true;
    VkPresentInfoKHR present={.sType=VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,.waitSemaphoreCount=1,.pWaitSemaphores=&vk_ready,.swapchainCount=1,.pSwapchains=&vk_swap,.pImageIndices=&i};
    result=vkQueuePresentKHR(vk_ctx.queue,&present);
    VK_OK(vkQueueWaitIdle(vk_ctx.queue));
    if(result!=VK_SUCCESS&&result!=VK_SUBOPTIMAL_KHR){fprintf(stderr,"Vulkan present: %d\n",result);return false;}
    return true;
}
static bool jm_vk_present(unsigned w,unsigned h){
    jm_vk_lock(NULL);bool ok=jm_vk_present_locked(w,h);jm_vk_unlock(NULL);return ok;
}
static void jm_vk_cleanup(void){
    if(vk_ctx.device && vk_gdpa){
        VK_D(vkDeviceWaitIdle);VK_D(vkDestroySemaphore);VK_D(vkDestroyCommandPool);VK_D(vkDestroySwapchainKHR);VK_D(vkDestroyDevice);
        vkDeviceWaitIdle(vk_ctx.device);
        if(vk_acquire)vkDestroySemaphore(vk_ctx.device,vk_acquire,NULL);
        if(vk_ready)vkDestroySemaphore(vk_ctx.device,vk_ready,NULL);
        if(vk_pool)vkDestroyCommandPool(vk_ctx.device,vk_pool,NULL);
        if(vk_swap)vkDestroySwapchainKHR(vk_ctx.device,vk_swap,NULL);
        if(vk_negotiation&&vk_negotiation->destroy_device)vk_negotiation->destroy_device();
        vkDestroyDevice(vk_ctx.device,NULL);
    }
    if(vk_instance){VK_I(vkDestroySurfaceKHR);VK_I(vkDestroyInstance);if(vk_surface)vkDestroySurfaceKHR(vk_instance,vk_surface,NULL);vkDestroyInstance(vk_instance,NULL);}
    free(vk_images);free(vk_seen);
}
#undef VK_I
#undef VK_D
#undef VK_OK
