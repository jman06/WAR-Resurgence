/* Native display adapter only; original Voodoo/DSP/guest state is untouched. */
#define COBJMACROS
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gpu_presenter.h"
#define WAR_DISPLAY_SLOTS 3
#define DROP(p) do { if(p){IUnknown_Release((IUnknown *)(p));(p)=NULL;} } while(0)
typedef struct {
    ID3D11Texture2D *raw;
    ID3D11Texture2D *palette;
    ID3D11Buffer *parameters;
    ID3D11ShaderResourceView *raw_view,*palette_view;
    ID3D11Query *done;
    uint32_t pens[65536];
    unsigned width,height;
    bool busy,palette_valid;
} WarDisplaySlot;
struct WarPresenter {
    ID3D11Device *device;
    ID3D11DeviceContext *context;
    IDXGISwapChain *swap;
    ID3D11Texture2D *output;
    ID3D11RenderTargetView *target;
    ID3D11VertexShader *vertex;
    ID3D11PixelShader *pixel;
    ID3D11RasterizerState *raster;
    WarDisplaySlot slot[WAR_DISPLAY_SLOTS];
    DWORD owner;
    unsigned width,height,last,next;
    bool image_valid,failed,smooth;
    uint64_t uploads,draws,busy_skips,palette_uploads,failures;
};
static const char shader[]= 
"cbuffer Settings:register(b0){uint4 area;uint4 sizes;}\n"
"Texture2D<uint> image:register(t0);Texture2D<uint> pens:register(t1);\n"
"float4 vs(uint id:SV_VertexID):SV_Position {\n"
"float2 p=float2((id<<1)&2,id&2);return float4(p*float2(2,-2)+float2(-1,1),0,1);}\n"
"float4 colorAt(int2 at) {\n"
"at=clamp(at,int2(0,0),int2(sizes.xy)-1);uint raw=image.Load(int3(at,0));\n"
"uint c=pens.Load(int3(raw&255,raw>>8,0));\n"
"return float4((c>>16)&255,(c>>8)&255,c&255,255)/255.0;}\n"
"float4 ps(float4 p:SV_Position):SV_Target {\n"
"uint2 q=(uint2)p.xy;\n"
"if(q.x<area.x||q.y<area.y||q.x>=area.x+area.z||q.y>=area.y+area.w)return float4(0,0,0,1);\n"
"if(sizes.z!=0) {float2 f=(p.xy-float2(area.xy))*float2(sizes.xy)/float2(area.zw)-0.5;\n"
"int2 a=int2(floor(f));float2 t=frac(f);return lerp(lerp(colorAt(a),colorAt(a+int2(1,0)),t.x),\n"
"lerp(colorAt(a+int2(0,1)),colorAt(a+int2(1,1)),t.x),t.y);}\n"
"uint2 at=(q-area.xy)*sizes.xy/area.zw;\n"
"uint raw=image.Load(int3(at,0));uint c=pens.Load(int3(raw&255,raw>>8,0));\n"
"return float4((c>>16)&255,(c>>8)&255,c&255,255)/255.0;}\n";
static bool owns(const WarPresenter *p){return p && p->owner==GetCurrentThreadId() && !p->failed;}
static WarPresentResult failure(WarPresenter *p,const char *operation,HRESULT status)
{
    if(p && !p->failed) {
        p->failed=true;++p->failures;
        fprintf(stderr,"HOST display-GPU failure operation=%s status=%08lx fallback=GDI\n",operation,(unsigned long)status);
    }
    return WAR_PRESENT_FAILED;
}
static WarPresentResult poll_slot(WarPresenter *p,WarDisplaySlot *s)
{
    if(!s->busy)return WAR_PRESENT_OK;
    BOOL done=FALSE;
    const HRESULT h=ID3D11DeviceContext_GetData(p->context,(ID3D11Asynchronous *)s->done,
        &done,sizeof done,D3D11_ASYNC_GETDATA_DONOTFLUSH);
    if(FAILED(h))return failure(p,"slot-query",h);
    if(h==S_FALSE || !done)return WAR_PRESENT_BUSY;
    s->busy=false;return WAR_PRESENT_OK;
}
static bool create_target(WarPresenter *p,unsigned width,unsigned height)
{
    if(!width || !height || width>4096 || height>4096)return false;
    HRESULT h;
    if(p->swap) {
        h=IDXGISwapChain_GetBuffer(p->swap,0,&IID_ID3D11Texture2D,(void **)&p->output);
    } else {
        D3D11_TEXTURE2D_DESC desc={0};
        desc.Width=width;desc.Height=height;desc.MipLevels=desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
        desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        h=ID3D11Device_CreateTexture2D(p->device,&desc,NULL,&p->output);
    }
    if(FAILED(h)){failure(p,"target",h);return false;}
    h=ID3D11Device_CreateRenderTargetView(p->device,(ID3D11Resource *)p->output,NULL,&p->target);
    if(FAILED(h)){failure(p,"target-view",h);return false;}
    p->width=width;p->height=height;return true;
}
WarPresenter *war_presenter_open(HWND window,unsigned width,unsigned height)
{
    if(!width || !height || width>4096 || height>4096)return NULL;
    WarPresenter *p=calloc(1,sizeof *p);if(!p)return NULL;
    p->owner=GetCurrentThreadId();HRESULT h;
    const D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,D3D_FEATURE_LEVEL_10_0};
    if(window) {
        DXGI_SWAP_CHAIN_DESC desc={0};desc.BufferDesc.Width=width;desc.BufferDesc.Height=height;
        desc.BufferDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
        desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;
        desc.OutputWindow=window;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        h=D3D11CreateDeviceAndSwapChain(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels,3,D3D11_SDK_VERSION,&desc,&p->swap,&p->device,NULL,&p->context);
    } else h=D3D11CreateDevice(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            levels,3,D3D11_SDK_VERSION,&p->device,NULL,&p->context);
    if(FAILED(h)){failure(p,"device",h);goto bad;}
    if(p->swap) {
        IDXGIDevice *dx=NULL;IDXGIAdapter *adapter=NULL;IDXGIFactory *factory=NULL;
        h=ID3D11Device_QueryInterface(p->device,&IID_IDXGIDevice,(void **)&dx);
        if(SUCCEEDED(h))h=IDXGIDevice_GetAdapter(dx,&adapter);
        if(SUCCEEDED(h))h=IDXGIAdapter_GetParent(adapter,&IID_IDXGIFactory,(void **)&factory);
        if(SUCCEEDED(h))h=IDXGIFactory_MakeWindowAssociation(factory,window,DXGI_MWA_NO_ALT_ENTER);
        DROP(factory);DROP(adapter);DROP(dx);
        if(FAILED(h)){failure(p,"window-association",h);goto bad;}
    }
    ID3DBlob *code=NULL,*errors=NULL;
    h=D3DCompile(shader,sizeof shader-1,"war-native-display",NULL,NULL,"vs","vs_4_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);DROP(errors);
    if(FAILED(h)){DROP(code);failure(p,"vertex-compile",h);goto bad;}
    h=ID3D11Device_CreateVertexShader(p->device,ID3D10Blob_GetBufferPointer(code),ID3D10Blob_GetBufferSize(code),NULL,&p->vertex);DROP(code);
    if(FAILED(h)){failure(p,"vertex",h);goto bad;}
    h=D3DCompile(shader,sizeof shader-1,"war-native-display",NULL,NULL,"ps","ps_4_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);DROP(errors);
    if(FAILED(h)){DROP(code);failure(p,"pixel-compile",h);goto bad;}
    h=ID3D11Device_CreatePixelShader(p->device,ID3D10Blob_GetBufferPointer(code),ID3D10Blob_GetBufferSize(code),NULL,&p->pixel);DROP(code);
    if(FAILED(h)){failure(p,"pixel",h);goto bad;}
    D3D11_RASTERIZER_DESC raster={0};raster.FillMode=D3D11_FILL_SOLID;raster.CullMode=D3D11_CULL_NONE;raster.DepthClipEnable=TRUE;
    h=ID3D11Device_CreateRasterizerState(p->device,&raster,&p->raster);
    if(FAILED(h)){failure(p,"raster",h);goto bad;}
    for(unsigned i=0;i<WAR_DISPLAY_SLOTS;++i) {
        D3D11_QUERY_DESC query={D3D11_QUERY_EVENT,0};
        h=ID3D11Device_CreateQuery(p->device,&query,&p->slot[i].done);
        if(FAILED(h)){failure(p,"query",h);goto bad;}
        D3D11_BUFFER_DESC buffer={0};buffer.ByteWidth=32;buffer.Usage=D3D11_USAGE_DEFAULT;
        buffer.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        h=ID3D11Device_CreateBuffer(p->device,&buffer,NULL,&p->slot[i].parameters);
        if(FAILED(h)){failure(p,"parameters",h);goto bad;}
    }
    if(!create_target(p,width,height))goto bad;
    return p;
bad:war_presenter_close(p);return NULL;
}
static bool create_slot(WarPresenter *p,WarDisplaySlot *s,unsigned width,unsigned height)
{
    DROP(s->raw_view);DROP(s->raw);
    D3D11_TEXTURE2D_DESC raw={0};raw.Width=width;raw.Height=height;raw.MipLevels=raw.ArraySize=1;
    raw.Format=DXGI_FORMAT_R16_UINT;raw.SampleDesc.Count=1;raw.Usage=D3D11_USAGE_DEFAULT;raw.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    HRESULT h=ID3D11Device_CreateTexture2D(p->device,&raw,NULL,&s->raw);
    if(SUCCEEDED(h))h=ID3D11Device_CreateShaderResourceView(p->device,(ID3D11Resource *)s->raw,NULL,&s->raw_view);
    if(FAILED(h)){failure(p,"raw-slot",h);return false;}
    if(!s->palette) {
        D3D11_TEXTURE2D_DESC palette={0};palette.Width=palette.Height=256;palette.MipLevels=palette.ArraySize=1;
        palette.Format=DXGI_FORMAT_R32_UINT;palette.SampleDesc.Count=1;
        palette.Usage=D3D11_USAGE_DEFAULT;palette.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        h=ID3D11Device_CreateTexture2D(p->device,&palette,NULL,&s->palette);
        if(SUCCEEDED(h))h=ID3D11Device_CreateShaderResourceView(p->device,(ID3D11Resource *)s->palette,NULL,&s->palette_view);
        if(FAILED(h)){failure(p,"palette-slot",h);return false;}
    }
    s->width=width;s->height=height;return true;
}
WarPresentResult war_presenter_submit(WarPresenter *p,const uint16_t *pixels,size_t words,
    unsigned width,unsigned height,unsigned stride,const WarScanout *scanout)
{
    if(!owns(p) || !pixels || !width || !height || width>1024 || height>1024 || stride<width || stride>1048576 ||
       (uint64_t)(height-1)*stride+width>words || (scanout && !scanout->ready))return WAR_PRESENT_FAILED;
    unsigned index=WAR_DISPLAY_SLOTS;
    for(unsigned n=0;n<WAR_DISPLAY_SLOTS;++n) {
        const unsigned i=(p->next+n)%WAR_DISPLAY_SLOTS;
        const WarPresentResult result=poll_slot(p,&p->slot[i]);
        if(result==WAR_PRESENT_FAILED)return result;
        if(result==WAR_PRESENT_OK){index=i;break;}
    }
    if(index==WAR_DISPLAY_SLOTS){++p->busy_skips;return WAR_PRESENT_BUSY;}
    WarDisplaySlot *s=&p->slot[index];
    if((!s->raw || s->width!=width || s->height!=height) && !create_slot(p,s,width,height))return WAR_PRESENT_FAILED;
    /* UpdateSubresource copies caller data during the call. Only an idle owned
       slot is updated; resource completion is queried once without spinning.
       Drivers may still spend time inside API calls; no universal latency claim. */
    ID3D11DeviceContext_UpdateSubresource(p->context,(ID3D11Resource *)s->raw,0,NULL,pixels,stride*2,0);
    bool changed=!s->palette_valid;
    if(scanout)changed=changed || memcmp(s->pens,scanout->pens,sizeof s->pens)!=0;
    else if(s->palette_valid)for(unsigned i=0;i<65536;++i)if(s->pens[i]!=war_scanout_raw((uint16_t)i)){changed=true;break;}
    if(changed) {
        if(scanout)memcpy(s->pens,scanout->pens,sizeof s->pens);
        else for(unsigned i=0;i<65536;++i)s->pens[i]=war_scanout_raw((uint16_t)i);
        ID3D11DeviceContext_UpdateSubresource(p->context,(ID3D11Resource *)s->palette,0,NULL,s->pens,256*4,0);
        s->palette_valid=true;++p->palette_uploads;
    }
    p->last=index;p->next=(index+1)%WAR_DISPLAY_SLOTS;p->image_valid=true;++p->uploads;
    return WAR_PRESENT_OK;
}
bool war_presenter_filter(WarPresenter *p,bool smooth)
{ if(!owns(p))return false;p->smooth=smooth;return true; }
WarPresentResult war_presenter_draw(WarPresenter *p,unsigned width,unsigned height,const WarViewport *viewport)
{
    if(!owns(p) || !viewport || !width || !height || width>4096 || height>4096 || viewport->x<0 || viewport->y<0 ||
       viewport->width<=0 || viewport->height<=0 || (uint64_t)viewport->x+viewport->width>width ||
       (uint64_t)viewport->y+viewport->height>height)return WAR_PRESENT_FAILED;
    if(!p->image_valid)return WAR_PRESENT_BUSY;
    if(width!=p->width || height!=p->height) {
        for(unsigned i=0;i<WAR_DISPLAY_SLOTS;++i) {
            const WarPresentResult r=poll_slot(p,&p->slot[i]);
            if(r!=WAR_PRESENT_OK){if(r==WAR_PRESENT_BUSY)++p->busy_skips;return r;}
        }
        ID3D11DeviceContext_ClearState(p->context);DROP(p->target);DROP(p->output);
        if(p->swap) {
            const HRESULT h=IDXGISwapChain_ResizeBuffers(p->swap,2,width,height,DXGI_FORMAT_B8G8R8A8_UNORM,0);
            if(FAILED(h))return failure(p,"resize",h);
        }
        if(!create_target(p,width,height))return WAR_PRESENT_FAILED;
    }
    WarDisplaySlot *s=&p->slot[p->last];const WarPresentResult r=poll_slot(p,s);
    if(r!=WAR_PRESENT_OK){if(r==WAR_PRESENT_BUSY)++p->busy_skips;return r;}
    const uint32_t params[]={viewport->x,viewport->y,viewport->width,viewport->height,s->width,s->height,p->smooth,0};
    ID3D11DeviceContext_UpdateSubresource(p->context,(ID3D11Resource *)s->parameters,0,NULL,params,0,0);
    const float black[]={0,0,0,1};ID3D11DeviceContext_ClearRenderTargetView(p->context,p->target,black);
    ID3D11DeviceContext_OMSetRenderTargets(p->context,1,&p->target,NULL);
    const D3D11_VIEWPORT full={0,0,(float)width,(float)height,0,1};
    ID3D11DeviceContext_RSSetViewports(p->context,1,&full);ID3D11DeviceContext_RSSetState(p->context,p->raster);
    ID3D11DeviceContext_IASetPrimitiveTopology(p->context,D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(p->context,p->vertex,NULL,0);ID3D11DeviceContext_PSSetShader(p->context,p->pixel,NULL,0);
    ID3D11DeviceContext_PSSetConstantBuffers(p->context,0,1,&s->parameters);
    ID3D11ShaderResourceView *views[]={s->raw_view,s->palette_view};ID3D11DeviceContext_PSSetShaderResources(p->context,0,2,views);
    ID3D11DeviceContext_Draw(p->context,3,0);
    ID3D11ShaderResourceView *empty[]={NULL,NULL};ID3D11DeviceContext_PSSetShaderResources(p->context,0,2,empty);
    ID3D11DeviceContext_End(p->context,(ID3D11Asynchronous *)s->done);s->busy=true;++p->draws;
    if(p->swap) {
        const HRESULT h=IDXGISwapChain_Present(p->swap,0,DXGI_PRESENT_DO_NOT_WAIT);
        if(h==DXGI_ERROR_WAS_STILL_DRAWING || h==DXGI_STATUS_OCCLUDED) {
            /* A refused Present may not submit the pending event query. Flush
               submits this owner's work without polling or waiting for it. */
            ID3D11DeviceContext_Flush(p->context);++p->busy_skips;return WAR_PRESENT_BUSY;
        }
        if(FAILED(h))return failure(p,"present",h);
    } else ID3D11DeviceContext_Flush(p->context);
    return WAR_PRESENT_OK;
}
bool war_presenter_readback(WarPresenter *p,uint32_t *pixels,size_t words)
{
    if(!owns(p) || p->swap || !pixels || words<(uint64_t)p->width*p->height)return false;
    ID3D11Texture2D *staging=NULL;D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(p->output,&desc);desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    HRESULT h=ID3D11Device_CreateTexture2D(p->device,&desc,NULL,&staging);if(FAILED(h))return false;
    ID3D11DeviceContext_CopyResource(p->context,(ID3D11Resource *)staging,(ID3D11Resource *)p->output);
    D3D11_MAPPED_SUBRESOURCE map;h=ID3D11DeviceContext_Map(p->context,(ID3D11Resource *)staging,0,D3D11_MAP_READ,0,&map);
    if(SUCCEEDED(h)) {
        if(map.RowPitch<p->width*4)h=E_FAIL;
        else for(unsigned y=0;y<p->height;++y)memcpy(pixels+(size_t)y*p->width,(uint8_t *)map.pData+(size_t)y*map.RowPitch,p->width*4);
        ID3D11DeviceContext_Unmap(p->context,(ID3D11Resource *)staging,0);
    }
    DROP(staging);return SUCCEEDED(h);
}
void war_presenter_report(const WarPresenter *p)
{
    if(!p)return;
    printf("HOST display-GPU uploads=%llu draws=%llu busy=%llu palette-uploads=%llu failures=%llu slots=3 guest-pointers=0 live-readbacks=0\n",
        (unsigned long long)p->uploads,(unsigned long long)p->draws,(unsigned long long)p->busy_skips,
        (unsigned long long)p->palette_uploads,(unsigned long long)p->failures);
}
void war_presenter_close(WarPresenter *p)
{
    if(!p || p->owner!=GetCurrentThreadId())return;
    if(p->context)ID3D11DeviceContext_ClearState(p->context);
    for(unsigned i=0;i<WAR_DISPLAY_SLOTS;++i) {
        WarDisplaySlot *s=&p->slot[i];DROP(s->raw_view);DROP(s->palette_view);DROP(s->raw);DROP(s->palette);DROP(s->parameters);DROP(s->done);
    }
    DROP(p->raster);DROP(p->pixel);DROP(p->vertex);DROP(p->target);DROP(p->output);
    DROP(p->swap);DROP(p->context);DROP(p->device);free(p);
}
