/* Fixed offscreen fixture data, never original game state or expected output. */
typedef struct {
    ID3D11Buffer *buffers[3];
    ID3D11ShaderResourceView *views[3];
} DecodeBindings;

static void decode_bindings_close(DecodeBindings *data)
{
    for(unsigned n=0;n<3;++n) {
        if(data->views[n])ID3D11ShaderResourceView_Release(data->views[n]);
        if(data->buffers[n])ID3D11Buffer_Release(data->buffers[n]);
        data->views[n]=NULL;data->buffers[n]=NULL;
    }
}

static bool decode_bindings_create(ID3D11Device *device,ID3D11DeviceContext *context,
                                   unsigned component,DecodeBindings *data)
{
    if(!device || !context || !data || component>=6u)return false;
    static uint32_t texture_words[32768],lookup[65536];
    uint32_t job[24]={0};
    const unsigned fmt=10u+component%3u;
    job[0]=fmt<<8;job[1]=131071u;job[13]=65536u;job[23]=component<3u?1u:0u;
    for(unsigned n=0;n<65536u;++n) {
        /* Direct decoding must ignore this deliberately distinct input table.
           Mutable mode must actually read it, checked independently on CPU. */
        lookup[n]=decode_cpu_texel(fmt,n)^UINT32_C(0x01020304);
        if(!(n&1u))texture_words[n/2u]=n|((n+1u)<<16);
    }
    const void *sources[3]={job,lookup,texture_words};
    const unsigned bytes[3]={sizeof job,sizeof lookup,sizeof texture_words};
    for(unsigned n=0;n<3;++n) {
        D3D11_BUFFER_DESC desc={0};desc.ByteWidth=bytes[n];desc.Usage=D3D11_USAGE_IMMUTABLE;
        desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags=n==2u?D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS:D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride=n==2u?0u:4u;
        D3D11_SUBRESOURCE_DATA initial={sources[n],0,0};
        if(FAILED(ID3D11Device_CreateBuffer(device,&desc,&initial,&data->buffers[n])))return false;
        D3D11_SHADER_RESOURCE_VIEW_DESC view={0};
        if(n==2u) {
            view.Format=DXGI_FORMAT_R32_TYPELESS;view.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;
            view.BufferEx.NumElements=bytes[n]/4u;view.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
        } else {
            view.Format=DXGI_FORMAT_UNKNOWN;view.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
            view.Buffer.NumElements=bytes[n]/4u;
        }
        if(FAILED(ID3D11Device_CreateShaderResourceView(device,(ID3D11Resource *)data->buffers[n],&view,&data->views[n])))return false;
    }
    ID3D11DeviceContext_CSSetShaderResources(context,1,3,data->views);
    return true;
}
