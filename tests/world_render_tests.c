#include "world/world_renderer.h"
#include "world/mesh_optimizer.h"
#include "renderer/memory.h"
#include <string.h>
#include <GLFW/glfw3.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition); goto cleanup; } } while (0)
/** Draws frames, pumping window events so resizes reach the renderer. */
static bool draw(AxRenderer *renderer, int frames)
{
    for (int i = 0; i < frames; ++i) {
        glfwPollEvents();
        if (!ax_renderer_draw(renderer)) return false;
    }
    return true;
}
typedef struct {
    AxRenderer *renderer;
    AxRenderNode world;
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    AxBuffer pixels;
} Capture;
/** Renders the actual world pipeline into a readable image after its normal prepass. */
static bool capture_frame(const AxRenderFrame *frame, void *user)
{
    Capture *capture = user;
    VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = capture->image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(frame->command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0,NULL,0,NULL,1,&barrier);
    VkRenderingAttachmentInfoKHR attachment = {.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO_KHR,
        .imageView = capture->view, .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
    VkRenderingInfoKHR rendering = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO_KHR,
        .renderArea = {{0,0}, frame->extent}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &attachment};
    frame->begin_rendering(frame->command, &rendering);
    AxRenderFrame target = *frame;
    target.device_state = capture->world.device_state;
    bool success = capture->world.record(&target, capture->world.user);
    frame->end_rendering(frame->command);
    barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(frame->command, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,0,NULL,0,NULL,1,&barrier);
    VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},
        .imageExtent = {frame->extent.width, frame->extent.height, 1}};
    vkCmdCopyImageToBuffer(frame->command, capture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, capture->pixels.handle,1,&copy);
    VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(frame->command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
    return success;
}
/** Keeps the capture node in the ordered pipeline; all work happens in its prepass. */
static bool capture_record(const AxRenderFrame *frame, void *user)
{
    (void)frame;
    (void)user;
    return true;
}
/** Creates an offscreen target matching the real world pipeline and framebuffer. */
static bool create_capture(Capture *capture, AxRenderer *r)
{
    capture->renderer = r;
    for (size_t i=0;i<r->node_count;++i) if (!strcmp(r->nodes[i].name,"world")) capture->world = r->nodes[i];
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = r->format, .extent = {r->extent.width,r->extent.height,1}, .mipLevels = 1,.arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    if (vkCreateImage(r->device,&image,NULL,&capture->image) != VK_SUCCESS) return false;
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(r->device,capture->image,&requirements);
    uint32_t type = ax_memory_type(r->physical,requirements.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) return false;
    VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = requirements.size,.memoryTypeIndex=type};
    if (vkAllocateMemory(r->device,&allocation,NULL,&capture->memory) != VK_SUCCESS ||
        vkBindImageMemory(r->device,capture->image,capture->memory,0) != VK_SUCCESS) return false;
    VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=capture->image,
        .viewType=VK_IMAGE_VIEW_TYPE_2D,.format=r->format,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1}};
    return vkCreateImageView(r->device,&view,NULL,&capture->view) == VK_SUCCESS &&
        ax_buffer_create(r,&capture->pixels,(VkDeviceSize)r->extent.width*r->extent.height*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,true) &&
        ax_renderer_register_node(r,&(AxRenderNode){.name="capture",.user=capture,.enabled=true,.prepass=capture_frame,.record=capture_record});
}
/** Releases offscreen validation resources after completion. */
static void destroy_capture(Capture *capture)
{
    AxRenderer *r = capture->renderer;
    if (!r) return;
    ax_renderer_remove_node(r,"capture");
    if (capture->view) vkDestroyImageView(r->device,capture->view,NULL);
    if (capture->image) vkDestroyImage(r->device,capture->image,NULL);
    if (capture->memory) vkFreeMemory(r->device,capture->memory,NULL);
    ax_buffer_destroy(r,&capture->pixels);
    *capture = (Capture){0};
}
/** Verifies rasterized planets, edits, targets, depth, resize, atomic publication, and GPU migration. */
int main(void)
{
    AxEvents events={0};
    AxWindow window={0};
    AxRenderer renderer={0};
    AxWorldRenderer world={0};
    AxCamera camera;
    Capture capture={0};
    AxScene scene={0};
    AxSurfaceRegion bodies[3]={0};
    AxWorldGeometry geometry={0},refined={0};
    int status=EXIT_FAILURE;
    uint8_t *baseline=NULL;
    AxAtlas atlas={.size=128,.count=1};
    size_t texels=ax_atlas_level_offset(atlas.size,atlas.count,AX_ATLAS_LEVELS);
    atlas.color=malloc(texels*sizeof(*atlas.color)); atlas.normal=malloc(texels*sizeof(*atlas.normal));
    AxMeshStats mesh_stats;
    AxPlanetDesc terra={.id=1,.radius=10};
    AxPlanetDesc luna={.id=2,.center={25,0,0},.radius=4,.surface_material=AX_MATERIAL_ROCK};
    CHECK(ax_scene_add_planet(&scene,&terra) && ax_scene_add_planet(&scene,&luna));
    atlas.bodies[0]=terra; atlas.bodies[0].terrain_height=100;
    AxPosition origin;
    CHECK(ax_position_from_meters(&origin,(double[3]){-16,-16,-16}));
    CHECK(ax_surface_build(ax_scene_planet(&scene,1),&origin,32,32,false,0,&bodies[0]));
    CHECK(ax_mesh_optimize(&bodies[0].mesh,32,1,NULL,&mesh_stats));
    CHECK(ax_position_from_meters(&origin,(double[3]){-8,-8,-8}));
    CHECK(ax_surface_build(ax_scene_planet(&scene,2),&origin,16,32,false,0,&bodies[1]));
    CHECK(ax_mesh_optimize(&bodies[1].mesh,16,0.5f,NULL,&mesh_stats));
    CHECK(ax_world_geometry_build(&scene,bodies,2,&geometry));
    ax_camera_init(&camera,(float[3]){0,0,0},0,0,NULL);
    CHECK(ax_window_create(&window,&events,320,240));
    CHECK(ax_renderer_create(&renderer,&window,&events,-1));
    CHECK(ax_world_renderer_create(&world,&renderer,&geometry,&camera));
    CHECK(ax_position_from_meters(&world.view_origin,(double[3]){0,0,40}));
    CHECK(draw(&renderer,3));
    VkExtent2D before=renderer.extent;
    glfwSetWindowSize(window.handle,400,300);
    CHECK(draw(&renderer,4));
    CHECK(renderer.extent.width!=before.width && renderer.extent.height!=before.height);
    CHECK(!ax_world_renderer_set_geometry(&world,&(AxWorldGeometry){0}));
    CHECK(world.geometry==&geometry);
    CHECK(create_capture(&capture,&renderer));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    uint8_t *pixels=capture.pixels.mapped;
    size_t center=((size_t)renderer.extent.height/2*renderer.extent.width+renderer.extent.width/2)*4;
    CHECK(pixels[center]+pixels[center+1]+pixels[center+2]>90);
    CHECK(pixels[0]+pixels[1]+pixels[2]<90);
    float tangent=tanf(camera.fov_y*0.5f);
    size_t moon_x=(size_t)((0.625f/(tangent*renderer.extent.width/renderer.extent.height)+1)*0.5f*renderer.extent.width);
    size_t moon=((size_t)renderer.extent.height/2*renderer.extent.width+moon_x)*4;
    CHECK(moon_x<renderer.extent.width && pixels[moon]+pixels[moon+1]+pixels[moon+2]>90);
    int surface_green=2*pixels[center+1]-pixels[center]-pixels[center+2];
    CHECK(surface_green>30);
    uint8_t dry_surface[3]={pixels[center],pixels[center+1],pixels[center+2]};
    uint8_t dry_moon[3]={pixels[moon],pixels[moon+1],pixels[moon+2]};
    world.ocean_radius=9;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(!memcmp(dry_surface,pixels+center,3));
    world.ocean_radius=12;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(abs((int)pixels[center]-dry_surface[0])+abs((int)pixels[center+1]-dry_surface[1])+abs((int)pixels[center+2]-dry_surface[2])>20);
    CHECK(!memcmp(dry_moon,pixels+moon,3));
    CHECK(ax_position_from_meters(&world.view_origin,(double[3]){0,0,11}));
    world.ocean_radius=0;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    uint8_t underwater_dry[3]={pixels[center],pixels[center+1],pixels[center+2]};
    world.ocean_radius=12;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(memcmp(underwater_dry,pixels+center,3));
    world.ocean_radius=0;
    CHECK(ax_position_from_meters(&world.view_origin,(double[3]){0,0,40}));
    CHECK(atlas.color && atlas.normal);
    for (size_t i=0;i<texels;++i) { atlas.color[i]=UINT32_C(0xff0000ff); atlas.normal[i]=UINT32_C(0xffff8080); }
    CHECK(ax_world_renderer_set_atlas(&world,&atlas));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    bool bgr=renderer.format==VK_FORMAT_B8G8R8A8_UNORM || renderer.format==VK_FORMAT_B8G8R8A8_SRGB;
    size_t red=center+(bgr ? 2 : 0),blue=center+(bgr ? 0 : 2);
    CHECK(pixels[red]>pixels[center+1]+60 && pixels[red]>pixels[blue]+60);
    CHECK(!memcmp(dry_moon,pixels+moon,3));
    uint8_t far_land[3]={pixels[center],pixels[center+1],pixels[center+2]};
    world.ocean_radius=terra.radius;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(!memcmp(far_land,pixels+center,3));
    for (size_t i=0;i<texels;++i) atlas.color[i]=UINT32_C(0x000000ff);
    CHECK(ax_world_renderer_set_atlas(&world,&atlas));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(pixels[blue]>pixels[red]);
    world.ocean_radius=0;
    AxAtlas oversized={.count=AX_ATLAS_MAX_BODIES+1};
    CHECK(!ax_world_renderer_set_atlas(&world,&oversized) && world.atlas==&atlas);
    CHECK(ax_world_renderer_set_atlas(&world,NULL));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(!memcmp(dry_surface,pixels+center,3));
    CHECK(ax_world_renderer_set_view(&world,AX_WORLD_VIEW_NORMALS));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(abs((int)pixels[center+1]-128)<20 && pixels[center]>230);
    CHECK(ax_world_renderer_set_view(&world,AX_WORLD_VIEW_WIREFRAME));
    CHECK(ax_world_renderer_set_geometry(&world,&geometry));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    size_t lines=0,dark=0;
    for (size_t y=renderer.extent.height/3;y<renderer.extent.height*2/3;++y)
        for (size_t x=renderer.extent.width/3;x<renderer.extent.width*2/3;++x) {
            size_t pixel=(y*renderer.extent.width+x)*4;
            if (pixels[pixel]+pixels[pixel+1]+pixels[pixel+2]>500) ++lines;
            if (pixels[pixel]+pixels[pixel+1]+pixels[pixel+2]<100) ++dark;
        }
    CHECK(lines>100 && dark>100);
    CHECK(!ax_world_renderer_set_view(&world,(AxWorldView)99) && world.view==AX_WORLD_VIEW_WIREFRAME);
    CHECK(ax_world_renderer_set_view(&world,AX_WORLD_VIEW_DEFAULT));
    double floor_x=-1.0,floor_y=-2.0,floor_z=sqrt(100-floor_x*floor_x-floor_y*floor_y);
    double distance=40-floor_z;
    size_t shadow_x=(size_t)((floor_x/(distance*tangent*renderer.extent.width/renderer.extent.height)+1)*0.5*renderer.extent.width);
    size_t shadow_y=(size_t)((-floor_y/(distance*tangent)+1)*0.5*renderer.extent.height);
    size_t shadow_pixel=(shadow_y*renderer.extent.width+shadow_x)*4;
    AxVolumeEdit block={.half_extent={1,1,1},.shape=AX_BRUSH_BOX,.material=AX_MATERIAL_BUILDING};
    CHECK(ax_position_from_meters(&block.position,(double[3]){0,0,11}));
    CHECK(ax_scene_edit(&scene,1,&block));
    CHECK(ax_position_from_meters(&origin,(double[3]){-16,-16,-16}));
    CHECK(ax_surface_build(ax_scene_planet(&scene,1),&origin,32,32,false,0,&bodies[0]));
    CHECK(ax_mesh_optimize(&bodies[0].mesh,32,1,NULL,&mesh_stats));
    CHECK(ax_world_geometry_build(&scene,bodies,2,&refined));
    CHECK(ax_world_renderer_set_geometry(&world,&refined));
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    int shadowed=pixels[shadow_pixel]+pixels[shadow_pixel+1]+pixels[shadow_pixel+2];
    world.shadows_enabled=false;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    int unshadowed=pixels[shadow_pixel]+pixels[shadow_pixel+1]+pixels[shadow_pixel+2];
    world.shadows_enabled=true;
    CHECK(shadowed+25<unshadowed);
    AxVolumeEdit excavation={.half_extent={3,3,3},.material=AX_MATERIAL_ROCK,.remove=true};
    CHECK(ax_position_from_meters(&excavation.position,(double[3]){0,0,10}));
    CHECK(ax_scene_edit(&scene,1,&excavation));
    CHECK(ax_position_from_meters(&origin,(double[3]){-4,-4,6}));
    CHECK(ax_surface_build(ax_scene_planet(&scene,1),&origin,8,16,AX_SURFACE_ALL_FACES,0,&bodies[2]));
    CHECK(ax_mesh_optimize(&bodies[2].mesh,8,0.5f,NULL,&mesh_stats));
    CHECK(ax_position_from_meters(&origin,(double[3]){-16,-16,-16}));
    CHECK(ax_surface_build(ax_scene_planet(&scene,1),&origin,32,32,false,0,&bodies[0]));
    CHECK(ax_mesh_optimize(&bodies[0].mesh,32,1,(float[4]){12,12,22,8},&mesh_stats));
    CHECK(ax_world_geometry_build(&scene,bodies,3,&refined));
    CHECK(ax_world_renderer_set_geometry(&world,&refined));
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    int excavated_green=2*pixels[center+1]-pixels[center]-pixels[center+2];
    CHECK(abs(excavated_green)<30 && excavated_green<surface_green);
    CHECK(ax_position_from_meters(&world.view_origin,(double[3]){0,0,14}));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(pixels[center]+pixels[center+1]+pixels[center+2]>90);
    ax_camera_init(&camera,NULL,0,-1.56f,(double[3]){1,0,0});
    CHECK(ax_position_from_meters(&world.view_origin,(double[3]){40,0,0}));
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    CHECK(pixels[center]+pixels[center+1]+pixels[center+2]>90);
    AxSurfaceVertex plane_vertices[4]={0};
    uint32_t plane_indices[6]={0,1,2,0,2,3};
    for (size_t i=0;i<4;++i) {
        float x=(i==1 || i==2) ? 80 : -80,y=i>=2 ? 80 : -80;
        plane_vertices[i]=(AxSurfaceVertex){.position={x,y,0.5f*x-0.3f*y},.normal={-0.431934f,0.259161f,0.863868f},.color=0xff4c9364};
    }
    AxSurfaceRegion plane={.planet=1,.extent=256,.mesh={.vertices=plane_vertices,.indices=plane_indices,.vertex_count=4,.index_count=6}};
    CHECK(ax_world_geometry_build(&scene,&plane,1,&refined));
    CHECK(ax_world_renderer_set_geometry(&world,&refined));
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    ax_camera_init(&camera,NULL,0,0,NULL);
    CHECK(ax_position_from_meters(&world.view_origin,(double[3]){0,0,40}));
    world.shadows_enabled=false;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    size_t bytes=(size_t)renderer.extent.width*renderer.extent.height*4;
    baseline=malloc(bytes); CHECK(baseline); memcpy(baseline,pixels,bytes);
    world.shadows_enabled=true;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    size_t acne=0;
    for (size_t y=renderer.extent.height/3;y<renderer.extent.height*2/3;++y)
        for (size_t x=renderer.extent.width/3;x<renderer.extent.width*2/3;++x) {
            size_t pixel=(y*renderer.extent.width+x)*4;
            for (size_t c=0;c<3;++c) if (abs((int)pixels[pixel+c]-baseline[pixel+c])>3) { ++acne; break; }
        }
    CHECK(acne==0);
    AxSurfaceVertex crease_vertices[6]={0};
    uint32_t crease_indices[12]={0,2,3,0,3,1,2,4,5,2,5,3};
    for (size_t i=0;i<6;++i) {
        float x=(float)(i/2)*80-80,y=(i&1) ? 80 : -80,slope=x<0 ? -0.25f : 0.25f;
        crease_vertices[i]=(AxSurfaceVertex){.position={x,y,fabsf(x)*0.25f},.normal={-slope*0.97f,0,0.97f},.color=0xff4c9364};
    }
    AxSurfaceRegion crease={.planet=1,.extent=256,.mesh={.vertices=crease_vertices,.indices=crease_indices,.vertex_count=6,.index_count=12}};
    CHECK(ax_world_geometry_build(&scene,&crease,1,&refined));
    CHECK(ax_world_renderer_set_geometry(&world,&refined));
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    world.shadows_enabled=false;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    memcpy(baseline,pixels,bytes);
    world.shadows_enabled=true;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    for (size_t y=renderer.extent.height/3;y<renderer.extent.height*2/3;++y)
        for (size_t x=renderer.extent.width/3;x<renderer.extent.width*2/3;++x) {
            size_t pixel=(y*renderer.extent.width+x)*4;
            for (size_t c=0;c<3;++c) if (abs((int)pixels[pixel+c]-baseline[pixel+c])>3) { ++acne; break; }
        }
    CHECK(acne==0);
    world.shadows_enabled=false;
    size_t fade_pixel=((size_t)renderer.extent.height/2*renderer.extent.width+renderer.extent.width/2)*4;
    for (size_t i=0;i<4;++i) plane_vertices[i].color=0xff0000ff;
    CHECK(ax_world_geometry_build(&scene,&plane,1,&refined));
    CHECK(ax_world_renderer_set_geometry(&world,&refined));
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    int outgoing[3]; for (size_t c=0;c<3;++c) outgoing[c]=pixels[fade_pixel+c];
    for (size_t i=0;i<4;++i) plane_vertices[i].color=0xffff0000;
    CHECK(ax_world_geometry_build(&scene,&plane,1,&refined));
    CHECK(world.fade==0 && ax_world_renderer_fade_geometry(&world,&refined));
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(world.fade==1 && draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    for (size_t c=0;c<3;++c) CHECK(abs((int)pixels[fade_pixel+c]-outgoing[c])<=1);
    for (int step=1;step<=6;++step) ax_world_renderer_advance(&world,1.0/48);
    CHECK(fabsf(world.fade-0.5f)<1e-4f);
    CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    int blended[3]; for (size_t c=0;c<3;++c) blended[c]=pixels[fade_pixel+c];
    ax_world_renderer_advance(&world,NAN); ax_world_renderer_advance(&world,-1);
    CHECK(fabsf(world.fade-0.5f)<1e-4f);
    ax_world_renderer_advance(&world,10);
    CHECK(world.fade>0.3f && world.fade<0.4f);
    for (int step=0;step<16;++step) ax_world_renderer_advance(&world,1.0/30);
    CHECK(world.fade==0 && draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
    for (size_t c=0;c<3;++c) {
        int incoming=pixels[fade_pixel+c];
        CHECK(abs(blended[c]-(outgoing[c]+incoming)/2)<=2);
    }
    CHECK(abs((int)pixels[fade_pixel]-outgoing[0])+abs((int)pixels[fade_pixel+2]-outgoing[2])>100);
    world.shadows_enabled=true;
    CHECK(!ax_world_renderer_fade_geometry(&world,&(AxWorldGeometry){0}) && world.fade==0);
    destroy_capture(&capture);
    world.ocean_radius=12;
    CHECK(ax_world_geometry_build(&scene,&plane,1,&refined));
    CHECK(ax_world_renderer_fade_geometry(&world,&refined) && world.fade==1);
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(draw(&renderer,1));
    glfwSetWindowSize(window.handle,360,280);
    CHECK(draw(&renderer,4) && world.fade==1);
    CHECK(ax_renderer_switch_device(&renderer,-1) && world.fade==0 && draw(&renderer,3));
    CHECK(ax_world_geometry_build(&scene,&plane,1,&refined));
    CHECK(ax_world_renderer_fade_geometry(&world,&refined) && world.fade==1);
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(draw(&renderer,1) && ax_world_renderer_set_view(&world,AX_WORLD_VIEW_NORMALS) && world.fade==0 && draw(&renderer,1));
    CHECK(ax_world_geometry_build(&scene,&plane,1,&refined));
    CHECK(ax_world_renderer_fade_geometry(&world,&refined) && world.fade==0);
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(ax_world_renderer_set_view(&world,AX_WORLD_VIEW_WIREFRAME));
    CHECK(ax_renderer_switch_device(&renderer,-1) && draw(&renderer,3));
    for (size_t i=0;i<4;++i) {
        float x=(i==1 || i==2) ? 1024 : -1024,z=i>=2 ? -1024 : 1024;
        plane_vertices[i]=(AxSurfaceVertex){.position={x,-0.3f,z},.normal={0,1,0},.color=0xff80a0b0};
    }
    CHECK(ax_world_geometry_build(&scene,&plane,1,&refined));
    CHECK(ax_world_renderer_set_geometry(&world,&refined));
    ax_world_geometry_destroy(&geometry); geometry=refined; refined=(AxWorldGeometry){0}; world.geometry=&geometry;
    CHECK(ax_world_renderer_set_view(&world,AX_WORLD_VIEW_DEFAULT));
    world.ocean_radius=1000000; world.ocean_center[1]=-1000000;
    world.local_up[0]=0; world.local_up[1]=1; world.local_up[2]=0;
    world.altitude=10; world.atmosphere_height=10000; world.shadows_enabled=false;
    ax_camera_init(&camera,NULL,0,0,NULL);
    CHECK(ax_position_from_meters(&world.view_origin,(double[3]){0,10,0}));
    CHECK(create_capture(&capture,&renderer));
    pixels=capture.pixels.mapped;
    center=((size_t)renderer.extent.height/2*renderer.extent.width+renderer.extent.width/2)*4;
    double nx=(2.0*(renderer.extent.width/2+0.5)/renderer.extent.width-1)*tanf(camera.fov_y/2)*renderer.extent.width/renderer.extent.height;
    double ny=(2.0*(renderer.extent.height/2+0.5)/renderer.extent.height-1)*tanf(camera.fov_y/2);
    double incidence=0.15,altitude_ratio=10.0/world.ocean_radius;
    double altitude_term=altitude_ratio*(2+altitude_ratio);
    double crossing=atan(ny)-asin(sqrt((incidence*incidence+altitude_term)/(1+altitude_term))*
        sqrt((1+nx*nx+ny*ny)/(1+ny*ny)));
    for (unsigned sample=0;sample<8;++sample) {
        world.water_time=sample*7;
        camera.pitch=(float)(crossing-0.00002);
        CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
        int before[3]={pixels[center],pixels[center+1],pixels[center+2]};
        camera.pitch=(float)(crossing+0.00002);
        CHECK(draw(&renderer,2) && vkDeviceWaitIdle(renderer.device)==VK_SUCCESS);
        int delta=0;
        for (size_t channel=0;channel<3;++channel) delta+=abs((int)pixels[center+channel]-before[channel]);
        CHECK(delta<=12);
    }
    status=EXIT_SUCCESS;
cleanup:
    free(baseline);
    free(atlas.color); free(atlas.normal);
    if (renderer.device) vkDeviceWaitIdle(renderer.device);
    destroy_capture(&capture);
    ax_world_renderer_destroy(&world);
    ax_renderer_destroy(&renderer);
    ax_window_destroy(&window);
    ax_world_geometry_destroy(&geometry); ax_world_geometry_destroy(&refined);
    for (size_t i=0;i<3;++i) ax_surface_destroy(&bodies[i]);
    ax_scene_destroy(&scene);
    return status;
}
