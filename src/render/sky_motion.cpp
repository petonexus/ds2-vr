#include "render/sky_motion.h"

#include "SkyCS.h"
#include "TrailCS.h"
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace render {
namespace {
using Microsoft::WRL::ComPtr;

// Only native COM objects are retained. No deleter or vtable in a reloadable DLL owns an in-flight command.
struct __declspec(uuid("c5aa4074-40cc-42ba-a63e-f42dbfd2c36b")) SkyEye;  // a new name whenever the layout below changes
struct __declspec(uuid("89b6f113-21ff-4606-b2df-8d755027b016")) SkyMarks;
struct __declspec(uuid("b6c7c4c7-2f43-4b39-8a07-51f7d3a0e6d4")) SkyViews;
struct __declspec(uuid("390b8abd-7aa0-4f6f-8084-e2fc5f325ce0")) SkyRoot;
struct __declspec(uuid("d07b42c9-cc9d-44a3-9099-b2d5f784f526")) SkyPass;
struct __declspec(uuid("8b670a8c-6c82-420e-ac91-161b880e76d6")) TrailRoot;
struct __declspec(uuid("e72385b5-c278-45ae-bf9d-ae5aa218bbae")) TrailPass;
struct __declspec(uuid("5d0a6d1e-3c0b-4c53-9a0e-6b1f0d8c7a42")) SkyBefore;  // the smaller one that the card may still be using, and since when
struct __declspec(uuid("a4f6c1b8-52d7-4e0c-8b39-0e7f5a2d9c16")) SkySince;

template<class T> bool Held(ID3D12Resource* owner, REFGUID tag, ComPtr<T>& found) {
    ComPtr<IUnknown> entry;
    UINT size=sizeof(IUnknown*);
    return SUCCEEDED(owner->GetPrivateData(tag,&size,entry.GetAddressOf())) && entry && SUCCEEDED(entry.As(&found));
}
// What one pair binds: what SkyMotion reads (2) and writes (4), then the two pictures of CleanTrails. The card is never kPairs behind.
constexpr UINT kPairs=16, kSkyReads=2, kSkyWrites=4, kSky=kSkyReads+kSkyWrites, kViews=kSky+2;
struct Scratch {
    ComPtr<ID3D12Resource> eye, marks;
    ComPtr<ID3D12DescriptorHeap> views;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    bool made=false;
};

struct Setup {
    UINT width,height,mark_pitch,keeps;
    std::array<float,24> rows;
    std::array<float,8> closer;
    UINT past,now,flags;
    float reach;
    std::array<float,4> beside;
    std::array<float,12> older;
};
static_assert(sizeof(Setup)==56*sizeof(UINT));  // of the 64 that a root signature holds, and the other two take three

// Constants, the marks as they lie in their buffer (u0), and a table of textures: `reads` from t0, `writes` from u1.
bool Compile(ID3D12Device* device, UINT constants, UINT reads, UINT writes, D3D12_SHADER_BYTECODE code, ComPtr<ID3D12RootSignature>& root,
             ComPtr<ID3D12PipelineState>& pass) {
    const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,reads,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,writes,1,0,reads}};
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants={0,0,constants};
    params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable={2,ranges};
    const D3D12_ROOT_SIGNATURE_DESC desc{3,params,0,nullptr,D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> signature;
    if (FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,nullptr)) ||
        FAILED(device->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
    D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};
    compute.pRootSignature=root.Get();
    compute.CS=code;
    return SUCCEEDED(device->CreateComputePipelineState(&compute,IID_PPV_ARGS(&pass)));
}

// `width`: of the eye. One drawn alone may need more than the tiles do. Then all of it is made anew, once, and what was there goes when the
// card is through with it.
bool GetScratch(ID3D12Device* device, ID3D12Resource* source, UINT width, UINT64 mark_bytes, std::uint32_t frame, Scratch& out) {
    ComPtr<ID3D12Resource> before;
    if (Held(source,__uuidof(SkyEye),out.eye)) {
        if (!Held(out.eye.Get(),__uuidof(SkyMarks),out.marks) || !Held(out.eye.Get(),__uuidof(SkyViews),out.views) ||
            !Held(out.eye.Get(),__uuidof(SkyRoot),out.root) || !Held(out.eye.Get(),__uuidof(SkyPass),out.pipeline)) return false;
        std::uint32_t since=0;
        UINT size=sizeof since;
        const bool waits=SUCCEEDED(out.eye->GetPrivateData(__uuidof(SkySince),&size,&since)) && size==sizeof since;
        if (waits && frame-since>kPairs) {
            out.eye->SetPrivateDataInterface(__uuidof(SkyBefore),nullptr);
            out.eye->SetPrivateData(__uuidof(SkySince),0,nullptr);
        }
        if (out.marks->GetDesc().Width>=mark_bytes && out.eye->GetDesc().Width>=width) return true;
        before=std::move(out.eye);
        mark_bytes=std::max(mark_bytes,out.marks->GetDesc().Width);
        out={};
    }
    out.made=true;
    const D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
    auto make=[&](const D3D12_RESOURCE_DESC& desc,D3D12_RESOURCE_STATES state,ComPtr<ID3D12Resource>& dst) {
        return SUCCEEDED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&dst)));
    };
    auto eye=source->GetDesc();
    eye.Width=std::max<UINT64>((eye.Width+15)/2,width);
    eye.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    eye.Alignment=0;
    if (!make(eye,kEyeInputState,out.eye)) return false;
    const D3D12_RESOURCE_DESC buf{D3D12_RESOURCE_DIMENSION_BUFFER,0,mark_bytes,1,1,1,DXGI_FORMAT_UNKNOWN,{1,0},D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                  D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    const D3D12_DESCRIPTOR_HEAP_DESC views{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,kPairs*kViews,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (!make(buf,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,out.marks) || FAILED(device->CreateDescriptorHeap(&views,IID_PPV_ARGS(&out.views))) ||
        !Compile(device,sizeof(Setup)/sizeof(UINT),kSkyReads,kSkyWrites,{SkyCS,sizeof SkyCS},out.root,out.pipeline)) return false;
    return SUCCEEDED(out.eye->SetPrivateDataInterface(__uuidof(SkyMarks),out.marks.Get())) &&
           SUCCEEDED(out.eye->SetPrivateDataInterface(__uuidof(SkyViews),out.views.Get())) &&
           SUCCEEDED(out.eye->SetPrivateDataInterface(__uuidof(SkyRoot),out.root.Get())) &&
           SUCCEEDED(out.eye->SetPrivateDataInterface(__uuidof(SkyPass),out.pipeline.Get())) &&
           (!before || (SUCCEEDED(out.eye->SetPrivateDataInterface(__uuidof(SkyBefore),before.Get())) &&
                        SUCCEEDED(out.eye->SetPrivateData(__uuidof(SkySince),sizeof frame,&frame)))) &&
           SUCCEEDED(source->SetPrivateDataInterface(__uuidof(SkyEye),out.eye.Get()));
}

// The places of one pair in the heap, written from `first` on.
class Views {
public:
    Views(ID3D12Device* device, ID3D12DescriptorHeap* heap, std::uint32_t frame, UINT first)
        : device_(device), step_(device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV)),
          cpu_(heap->GetCPUDescriptorHandleForHeapStart()), table_(heap->GetGPUDescriptorHandleForHeapStart()) {
        const auto place=UINT64{frame%kPairs*kViews+first}*step_;
        cpu_.ptr+=static_cast<SIZE_T>(place);
        table_.ptr+=place;
    }
    void Read(ID3D12Resource* texture, DXGI_FORMAT format) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format=format;
        view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels=1;
        device_->CreateShaderResourceView(texture,&view,cpu_);
        cpu_.ptr+=step_;
    }
    void Write(ID3D12Resource* texture, DXGI_FORMAT format) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format=format;
        view.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        device_->CreateUnorderedAccessView(texture,nullptr,&view,cpu_);
        cpu_.ptr+=step_;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE table() const { return table_; }

private:
    ID3D12Device* device_;
    UINT step_;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu_;
    D3D12_GPU_DESCRIPTOR_HANDLE table_;
};

// The host binds its heaps, its root signature and its program again after the upscaler, so these stay bound.
void Run(ID3D12GraphicsCommandList* list, ID3D12DescriptorHeap* heap, ID3D12RootSignature* root, ID3D12PipelineState* pass, const void* constants,
         UINT count, ID3D12Resource* marks, D3D12_GPU_DESCRIPTOR_HANDLE table, UINT width, UINT height) {
    list->SetDescriptorHeaps(1,&heap);
    list->SetComputeRootSignature(root);
    list->SetPipelineState(pass);
    list->SetComputeRoot32BitConstants(0,count,constants,0);
    list->SetComputeRootUnorderedAccessView(1,marks->GetGPUVirtualAddress());
    list->SetComputeRootDescriptorTable(2,table);
    list->Dispatch((width+7)/8,(height+7)/8,1);
}

// The program for the trails, which stays with the eye as everything above does. It writes into the finished picture where that lies, and
// a card that DLSS runs on can.
bool TrailProgram(ID3D12Device* device, ID3D12Resource* owner, UINT constants, ComPtr<ID3D12RootSignature>& root, ComPtr<ID3D12PipelineState>& pass) {
    if (Held(owner,__uuidof(TrailPass),pass)) return Held(owner,__uuidof(TrailRoot),root);
    D3D12_FEATURE_DATA_FORMAT_SUPPORT can{DXGI_FORMAT_R11G11B10_FLOAT};
    constexpr auto both=D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD|D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,&can,sizeof can)) && (can.Support2&both)==both &&
           Compile(device,constants,1,1,{TrailCS,sizeof TrailCS},root,pass) &&
           SUCCEEDED(owner->SetPrivateDataInterface(__uuidof(TrailRoot),root.Get())) &&
           SUCCEEDED(owner->SetPrivateDataInterface(__uuidof(TrailPass),pass.Get()));
}

// The two parts of the marks: the vectors as the game gave them, with their marks, of two frames in turns. A line has room for the eye twice,
// for beside an eye drawn alone lies what moved by itself, and for all that the game may draw. It is as long in the frame before, or that one
// is not asked: `follows` holds for the same size only.
struct Lines {
    UINT pitch;
    UINT64 part;
    Lines(const D3D12_RESOURCE_DESC& vectors, UINT width)
        : pitch(static_cast<UINT>((std::max<UINT64>(vectors.Width,2*UINT64{width})*4+255)&~255ull)), part(UINT64{pitch}*vectors.Height) {}
    UINT of(std::uint32_t frame) const { return static_cast<UINT>((frame&1)*part); }
};

struct Barriers {
    D3D12_RESOURCE_BARRIER data[5]{};
    UINT n=0;
    void Add(const D3D12_RESOURCE_BARRIER& barrier) { data[n++]=barrier; }
    void Add(ID3D12Resource* resource,D3D12_RESOURCE_STATES old,D3D12_RESOURCE_STATES now) {
        if (old!=now) data[n++].Transition={resource,0,old,now};
    }
    void Send(ID3D12GraphicsCommandList* list) {
        if (n) list->ResourceBarrier(n,data);
    }
    void Reverse(ID3D12GraphicsCommandList* list) {
        for (UINT i=0;i<n;++i) if (data[i].Type==D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) std::swap(data[i].Transition.StateBefore,data[i].Transition.StateAfter);
        Send(list);
    }
};
D3D12_RESOURCE_BARRIER Written(ID3D12Resource* resource) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource=resource;
    return barrier;
}
// As it came, if a compute shader may read it like that.
D3D12_RESOURCE_STATES Readable(D3D12_RESOURCE_STATES state) { return state&kEyeInputState ? state : kEyeInputState; }
}  // namespace

ID3D12Resource* SkyMotion(ID3D12GraphicsCommandList* list, EyePlace right, EyeSource vectors,
                          ID3D12Resource* depth, D3D12_RESOURCE_STATES depth_state,
                          const EyeWarp& warp, bool follows, std::string& why, const PairMotion* kept) {
    const auto refuse=[&](const char* reason)->ID3D12Resource* { why=reason; return nullptr; };
    const auto width=right.width, height=right.height;
    if (!list || !depth || !vectors.eye || !vectors.whole || depth==vectors.whole || depth==vectors.eye ||
        vectors.eye==vectors.whole || right.left!=width || !width || !height || width>4096 || height>4096 ||
        !std::ranges::all_of(warp.rows,[](float x){return std::isfinite(x);}) ||
        !std::ranges::all_of(warp.closer,[](float x){return std::isfinite(x);}) ||
        (warp.older && (warp.older->tile>1 || !std::ranges::all_of(warp.older->rows,[](float x){return std::isfinite(x);}) ||
                        !std::ranges::all_of(warp.older->closer,[](float x){return std::isfinite(x);}) ||
                        !std::ranges::all_of(warp.older->beside,[](float x){return std::isfinite(x);})))) return refuse("invalid motion inputs");
    const auto type=list->GetType();
    if (type!=D3D12_COMMAND_LIST_TYPE_DIRECT && type!=D3D12_COMMAND_LIST_TYPE_COMPUTE) return refuse("not a compute list");
    const auto readable=[&](D3D12_RESOURCE_STATES state) {
        UINT known=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        if (type==D3D12_COMMAND_LIST_TYPE_DIRECT) known|=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_DEPTH_READ;
        return state==D3D12_RESOURCE_STATE_COPY_SOURCE || (state!=0 && !(state&~known));
    };
    if (!readable(depth_state) || !readable(vectors.state)) return refuse("unrecognized input state");
    const auto fits=[&](const D3D12_RESOURCE_DESC& d, DXGI_FORMAT format, UINT w) {
        return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.DepthOrArraySize==1 && d.SampleDesc.Count==1 &&
               d.MipLevels==1 && d.Format==format && d.Width>=w && d.Width<=8192 && d.Height>=height && d.Height<=4096;
    };
    const auto z=depth->GetDesc(), v=vectors.whole->GetDesc();
    const auto eye=vectors.eye->GetDesc();
    const UINT across=warp.single ? width : width*2;
    if (!fits(z,DXGI_FORMAT_R32G8X24_TYPELESS,across) || !fits(v,DXGI_FORMAT_R16G16_FLOAT,across) ||
        !fits(eye,DXGI_FORMAT_R16G16_FLOAT,warp.single ? 1 : width) || !(eye.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)) return refuse("unrecognized atlas");
    ComPtr<ID3D12Device> device;
    if (FAILED(vectors.whole->GetDevice(IID_PPV_ARGS(&device)))) return refuse("device unavailable");
    const auto same=[&](ID3D12DeviceChild* c) {
        ComPtr<ID3D12Device> other;
        return SUCCEEDED(c->GetDevice(IID_PPV_ARGS(&other))) && device.Get()==other.Get();
    };
    if (!same(list)||!same(depth)||!same(vectors.eye)) return refuse("different device");
    // Sized for the resource's full resolution, so a different game scale cannot invalidate the scratch. A pixel is judged by what the game
    // gave to those around it, by whether the game wrote it at all, and by what was there before.
    Scratch s;
    const Lines lines(v,width);
    if (!GetScratch(device.Get(),vectors.whole,width,2*lines.part,warp.frame,s) || s.eye.Get()==vectors.eye || !s.marks->GetGPUVirtualAddress())
        return refuse("sky resources unavailable");
    const bool keeps=kept && kept->depth && kept->motion;

    Views views(device.Get(),s.views.Get(),warp.frame,0);
    views.Read(depth,DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS);
    views.Read(vectors.whole,v.Format);
    for (auto* to : {s.eye.Get(),vectors.eye,keeps ? kept->motion.Get() : nullptr}) views.Write(to,v.Format);
    views.Write(keeps ? kept->depth.Get() : nullptr,DXGI_FORMAT_R32_FLOAT);
    Barriers in;
    in.Add(depth,depth_state,Readable(depth_state));
    in.Add(vectors.whole,vectors.state,Readable(vectors.state));
    in.Add(s.eye.Get(),kEyeInputState,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    in.Add(vectors.eye,kEyeInputState,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    in.Send(list);
    Setup args{width,height,lines.pitch,keeps,warp.rows,warp.closer,lines.of(warp.frame-1),lines.of(warp.frame),follows && !s.made ? 1u : 0u,warp.reach,{},{}};
    if (follows && !s.made && warp.told) args.flags|=16u;
    if (warp.older) {
        args.flags|=2u<<warp.older->tile;
        args.beside=warp.older->beside;
        if (warp.older->alone && !warp.older->tile) args.flags|=8u;
        args.older=warp.older->rows;
        for (std::size_t i=0;i<3;++i) args.older[i*4+3]=warp.older->closer[i];
    }
    Run(list,s.views.Get(),s.root.Get(),s.pipeline.Get(),&args,sizeof(args)/sizeof(UINT),s.marks.Get(),views.table(),across,height);
    in.Add(Written(s.marks.Get()));
    in.Reverse(list);
    return s.eye.Get();
}

bool RoomFor(ID3D12Resource* vectors, EyePlace right, PairMotion& kept, std::vector<ComPtr<ID3D12Resource>>& replaced, bool single) {
    ComPtr<ID3D12Device> device;
    const auto most=vectors->GetDesc();
    const UINT width=right.width*(single ? 1 : 2), height=right.height;
    if (most.Width<width || most.Height<height || FAILED(vectors->GetDevice(IID_PPV_ARGS(&device)))) return false;
    const auto fit=[&](ComPtr<ID3D12Resource>& texture, DXGI_FORMAT format) {
        const bool grows=texture!=nullptr;
        if (grows) {
            const auto had=texture->GetDesc();
            if (had.Width>=width && had.Height>=height && had.Width<=most.Width && had.Height<=most.Height) return true;
            replaced.push_back(std::move(texture));
        }
        const D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D,0,grows ? most.Width : width,grows ? most.Height : height,1,1,format,
                                       {1,0},D3D12_TEXTURE_LAYOUT_UNKNOWN,D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS|D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        return SUCCEEDED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,
                                                         IID_PPV_ARGS(&texture)));
    };
    if (!fit(kept.depth,DXGI_FORMAT_R32_FLOAT) || !fit(kept.motion,DXGI_FORMAT_R16G16_FLOAT)) return false;
    kept.width=right.width;
    kept.height=right.height;
    return true;
}

bool CleanTrails(ID3D12GraphicsCommandList* list, ID3D12Resource* vectors, Seen colour, Seen picture, EyePlace drawn, EyePlace shown,
                 std::uint32_t frame, std::string& why, bool single) {
    const auto refuse=[&](const char* reason) { why=reason; return false; };
    if (!list || !vectors || !colour.resource || !picture.resource || colour.resource==picture.resource ||
        colour.resource==vectors || picture.resource==vectors || drawn.left!=drawn.width || shown.left!=shown.width)
        return refuse("invalid trail inputs");
    const auto fits=[](const D3D12_RESOURCE_DESC& d, EyePlace eye, UINT across) {
        return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.DepthOrArraySize==1 && d.SampleDesc.Count==1 && d.MipLevels==1 &&
               d.Format==DXGI_FORMAT_R11G11B10_FLOAT && eye.width && eye.height && eye.width<=4096 && eye.height<=4096 &&
               d.Width>=across && d.Height>=eye.height;
    };
    const UINT across=single ? drawn.width : drawn.width*2;
    const auto c=colour.resource->GetDesc(), p=picture.resource->GetDesc(), v=vectors->GetDesc();
    const Lines lines(v,drawn.width);
    if (!fits(c,drawn,across) || !fits(p,shown,shown.width*2) || v.Width<across || v.Height<drawn.height) return refuse("unrecognized pictures");
    if (!(p.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)) return refuse("a picture that cannot be written");
    ComPtr<ID3D12Resource> eye, marks;
    ComPtr<ID3D12DescriptorHeap> heap;
    if (!Held(vectors,__uuidof(SkyEye),eye) || !Held(eye.Get(),__uuidof(SkyMarks),marks) || !Held(eye.Get(),__uuidof(SkyViews),heap) ||
        marks->GetDesc().Width<2*lines.part) return refuse("no marks of flakes");
    ComPtr<ID3D12Device> device;
    if (FAILED(vectors->GetDevice(IID_PPV_ARGS(&device)))) return refuse("device unavailable");
    const UINT args[]{drawn.width,drawn.height,shown.width,shown.height,lines.pitch,lines.of(frame)};
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pass;
    if (!TrailProgram(device.Get(),eye.Get(),static_cast<UINT>(std::size(args)),root,pass)) return refuse("trail resources unavailable");

    Views views(device.Get(),heap.Get(),frame,kSky);
    views.Read(colour.resource,c.Format);
    views.Write(picture.resource,p.Format);
    Barriers in;
    in.Add(colour.resource,colour.state,Readable(colour.state));
    in.Add(picture.resource,picture.state,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    // (DLSS or a copy has just written it: without a change of its state the card would not wait)
    if (picture.state==D3D12_RESOURCE_STATE_UNORDERED_ACCESS) in.Add(Written(picture.resource));
    in.Send(list);
    Run(list,heap.Get(),root.Get(),pass.Get(),args,static_cast<UINT>(std::size(args)),marks.Get(),views.table(),single ? shown.width : shown.width*2,shown.height);
    in.Reverse(list);
    return true;
}
}  // namespace render
