/*
 * Project VI no-game smoke test. Uses only Windows, DXGI and D3D12.
 * No game files, shaders, third-party libraries or network access.
 */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include "vi_guest_rect.h"
#include "vi_guest_fs.h"
#include "vi_guest_input.h"
#include <dxgi1_4.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace {
struct Failure {
    const char* operation;
    HRESULT code;
};

void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) throw Failure{operation, hr};
}

void check_win(bool ok, const char* operation) {
    if (!ok) {
        const DWORD code = GetLastError();
        throw Failure{operation, code ? HRESULT_FROM_WIN32(code) : E_FAIL};
    }
}

template<class T> struct Com {
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
    T** put() { return &p; } // Only used on empty outputs.
};

struct Event {
    HANDLE value = nullptr;
    ~Event() { if (value) CloseHandle(value); }
};

D3D12_HEAP_PROPERTIES heap_properties(D3D12_HEAP_TYPE type);

constexpr DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr std::array<float, 4> black = {0, 0, 0, 1};
constexpr std::array<float, 4> cyan = {0, 1, 1, 1};
constexpr std::array<float, 4> orange = {1, 0.5f, 0, 1};

// Synthetic rectangle only. No proprietary shaders or Xbox binary ABI.
constexpr char shader[] = R"hlsl(
cbuffer Tint : register(b0) { float4 color; }
float4 vs(float2 xy : POSITION) : SV_Position { return float4(xy, 0, 1); }
float4 ps() : SV_Target { return color; }
)hlsl";

void shader_stage(const char* entry, const char* target, Com<ID3DBlob>& compiled) {
    Com<ID3DBlob> errors;
    const auto hr = D3DCompile(shader, sizeof shader - 1, nullptr, nullptr, nullptr,
                               entry, target, D3DCOMPILE_ENABLE_STRICTNESS, 0,
                               compiled.put(), errors.put());
    if (FAILED(hr) && errors.p)
        std::fwrite(errors->GetBufferPointer(), 1, errors->GetBufferSize(), stderr);
    check(hr, "Compile Project VI test shader");
}

vi::HostTriangles require_fixture_geometry(const std::uint8_t* packet, std::size_t count) {
    vi::HostTriangles triangles{};
    if (!vi::decode_guest_rect(packet, count, triangles))
        throw Failure{"Reject invalid synthetic rectangle packet before D3D12 initialization", E_INVALIDARG};
    return triangles;
}

struct RectanglePipeline {
    Com<ID3D12RootSignature> root;
    Com<ID3D12PipelineState> state;
    Com<ID3D12Resource> buffer;
    D3D12_VERTEX_BUFFER_VIEW vertices{};

    explicit RectanglePipeline(ID3D12Device* device, const vi::HostTriangles& triangle_list) {
        D3D12_ROOT_PARAMETER color{};
        color.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        color.Constants.Num32BitValues = 4;
        color.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC signature{};
        signature.NumParameters = 1;
        signature.pParameters = &color;
        signature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        Com<ID3DBlob> serialized;
        Com<ID3DBlob> errors;
        check(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1,
              serialized.put(), errors.put()), "Serialize rectangle root signature");
        check(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
              IID_PPV_ARGS(root.put())), "Create rectangle root signature");

        Com<ID3DBlob> vs, ps;
        shader_stage("vs", "vs_5_0", vs);
        shader_stage("ps", "ps_5_0", ps);
        const D3D12_INPUT_ELEMENT_DESC pos{
            "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.p;
        desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        desc.InputLayout = {&pos, 1};
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        const D3D12_RENDER_TARGET_BLEND_DESC no_blend{FALSE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ZERO,
            D3D12_BLEND_OP_ADD, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
            D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL};
        for (auto& target : desc.BlendState.RenderTarget) target = no_blend;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        const D3D12_DEPTH_STENCILOP_DESC no_stencil{
            D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
            D3D12_COMPARISON_FUNC_ALWAYS
        };
        desc.DepthStencilState.FrontFace = no_stencil;
        desc.DepthStencilState.BackFace = no_stencil;
        desc.SampleMask = UINT_MAX;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = format;
        desc.SampleDesc.Count = 1;
        check(device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(state.put())),
              "Create rectangle pipeline");

        D3D12_RESOURCE_DESC vertex_desc{};
        vertex_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        vertex_desc.Width = sizeof(triangle_list);
        vertex_desc.Height = vertex_desc.DepthOrArraySize = vertex_desc.MipLevels = 1;
        vertex_desc.SampleDesc.Count = 1;
        vertex_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const auto upload = heap_properties(D3D12_HEAP_TYPE_UPLOAD);
        check(device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &vertex_desc,
              D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(buffer.put())),
              "Create rectangle vertex buffer");
        static_assert(sizeof(vi::VertexXY) == 2 * sizeof(float));
        void* mapped = nullptr;
        const D3D12_RANGE no_read{0, 0};
        check(buffer->Map(0, &no_read, &mapped), "Map rectangle vertex buffer");
        std::memcpy(mapped, triangle_list.data(), sizeof(triangle_list));
        const D3D12_RANGE written{0, sizeof(triangle_list)};
        buffer->Unmap(0, &written);
        vertices = {buffer->GetGPUVirtualAddress(), sizeof(triangle_list), sizeof(vi::VertexXY)};
    }

    void draw(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE view,
              LONG width, LONG height, LONG split, const vi::RectDrawList& commands) const {
        const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width),
                                    static_cast<float>(height), 0, 1};
        list->ClearRenderTargetView(view, black.data(), 0, nullptr);
        list->SetGraphicsRootSignature(root.p);
        list->SetPipelineState(state.p);
        list->RSSetViewports(1, &viewport);
        list->OMSetRenderTargets(1, &view, FALSE, nullptr);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->IASetVertexBuffers(0, 1, &vertices);
        for (std::size_t i = 0; i < commands.count; ++i) {
            const bool accent = commands.draws[i] == vi::RectColor::orange;
            const auto& color = accent ? orange : cyan;
            const D3D12_RECT clip{accent ? split : 0, 0, width, height};
            list->RSSetScissorRects(1, &clip);
            list->SetGraphicsRoot32BitConstants(0, 4, color.data(), 0);
            list->DrawInstanced(6, 1, 0, 0);
        }
    }
};

struct Gpu {
    Com<IDXGIFactory4> factory;
    Com<ID3D12Device> device;
    Com<ID3D12CommandQueue> queue;
    Com<ID3D12CommandAllocator> allocator;
    Com<ID3D12GraphicsCommandList> list;
    Com<ID3D12Fence> fence;
    Event event;
    UINT64 serial = 0;

    explicit Gpu(bool warp) {
        check(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.put())), "CreateDXGIFactory2");
        if (warp) {
            Com<IDXGIAdapter> adapter;
            check(factory->EnumWarpAdapter(IID_PPV_ARGS(adapter.put())), "EnumWarpAdapter");
            check(D3D12CreateDevice(adapter.p, D3D_FEATURE_LEVEL_11_0,
                                    IID_PPV_ARGS(device.put())), "D3D12CreateDevice (WARP)");
        } else {
            check(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0,
                                    IID_PPV_ARGS(device.put())), "D3D12CreateDevice (use --warp if needed)");
        }
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(device->CreateCommandQueue(&q, IID_PPV_ARGS(queue.put())), "CreateCommandQueue");
        check(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(allocator.put())), "CreateCommandAllocator");
        check(device->CreateCommandList(0, q.Type, allocator.p, nullptr,
                                        IID_PPV_ARGS(list.put())), "CreateCommandList");
        check(list->Close(), "Close initial command list");
        check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.put())), "CreateFence");
        event.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        check_win(event.value != nullptr, "CreateEventW");
    }

    void begin() {
        check(allocator->Reset(), "Reset command allocator");
        check(list->Reset(allocator.p, nullptr), "Reset command list");
    }

    void barrier(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = resource;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = before;
        b.Transition.StateAfter = after;
        list->ResourceBarrier(1, &b);
    }

    void submit() {
        check(list->Close(), "Close command list");
        ID3D12CommandList* batch[]{list.p};
        queue->ExecuteCommandLists(1, batch);
    }

    void wait() {
        check(queue->Signal(fence.p, ++serial), "Signal fence");
        check(fence->SetEventOnCompletion(serial, event.value), "SetEventOnCompletion");
        const auto status = WaitForSingleObject(event.value, 10000);
        if (status == WAIT_TIMEOUT) throw Failure{"Wait for GPU (10 seconds)", HRESULT_FROM_WIN32(WAIT_TIMEOUT)};
        check_win(status == WAIT_OBJECT_0, "WaitForSingleObject");
        check(device->GetDeviceRemovedReason(), "Device removed");
    }

    void views(Com<ID3D12DescriptorHeap>& heap, UINT count) {
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        desc.NumDescriptors = count;
        check(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(heap.put())), "CreateDescriptorHeap");
    }
};

D3D12_HEAP_PROPERTIES heap_properties(D3D12_HEAP_TYPE type) {
    D3D12_HEAP_PROPERTIES h{};
    h.Type = type;
    h.CreationNodeMask = 1;
    h.VisibleNodeMask = 1;
    return h;
}

vi::RectDrawList fixture_draws(bool overdraw) {
    vi::RectDrawList list{};
    const auto& first = vi::rect_stream_cyan;
    const auto& second = vi::rect_stream_overdraw;
    if (!vi::decode_rect_stream(overdraw ? second.data() : first.data(),
                                overdraw ? second.size() : first.size(), list))
        throw Failure{"Decode synthetic rectangle draw stream", E_INVALIDARG};
    return list;
}

struct Scene {
    vi::GuestKeyboard keys;
    bool alternate = false;

    bool consume_input() noexcept {
        if (!keys.key(VK_SPACE).pressed) return false;
        alternate = !alternate;
        return true;
    }
};

int self_test(const std::uint8_t* packet, std::size_t size, UINT expected_left = 2) {
    auto malformed = vi::rect_stream_overdraw;
    malformed.back() = 0xff; // a bad last draw must invalidate the whole stream
    vi::RectDrawList rejected{};
    if (vi::decode_rect_stream(malformed.data(), malformed.size(), rejected) || rejected.count)
        throw Failure{"Reject invalid synthetic draw stream before D3D12 initialization", E_FAIL};
    const auto triangles = require_fixture_geometry(packet, size);
    Gpu gpu(true);
    RectanglePipeline rectangle(gpu.device.p, triangles);
    Com<ID3D12Resource> target;
    Com<ID3D12Resource> readback;
    Com<ID3D12DescriptorHeap> heap;
    constexpr UINT edge = 8;
    D3D12_RESOURCE_DESC tex{};
    tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    tex.Width = tex.Height = edge;
    tex.DepthOrArraySize = tex.MipLevels = 1;
    tex.Format = format;
    tex.SampleDesc.Count = 1;
    tex.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    const auto local = heap_properties(D3D12_HEAP_TYPE_DEFAULT);
    check(gpu.device->CreateCommittedResource(&local, D3D12_HEAP_FLAG_NONE, &tex,
          D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(target.put())), "Create test texture");

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 bytes = 0;
    gpu.device->GetCopyableFootprints(&tex, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
    const UINT64 pixel_span = UINT64{edge - 1} * layout.Footprint.RowPitch + edge * 4;
    if (bytes > 65536 || layout.Footprint.RowPitch < edge * 4 ||
        layout.Offset > bytes || bytes - layout.Offset < pixel_span)
        throw Failure{"Validate readback layout", E_FAIL};

    D3D12_RESOURCE_DESC buffer{};
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = bytes;
    buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const auto cpu = heap_properties(D3D12_HEAP_TYPE_READBACK);
    check(gpu.device->CreateCommittedResource(&cpu, D3D12_HEAP_FLAG_NONE, &buffer,
          D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(readback.put())), "Create readback buffer");

    gpu.views(heap, 1);
    const auto view = heap->GetCPUDescriptorHandleForHeapStart();
    gpu.device->CreateRenderTargetView(target.p, nullptr, view);
    D3D12_TEXTURE_COPY_LOCATION from{};
    from.pResource = target.p;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION to{};
    to.pResource = readback.p;
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = layout;

    Scene scene;
    constexpr auto repeat = static_cast<std::intptr_t>(1u << 30);
    struct InputFrame { UINT message; WPARAM key; std::intptr_t flags; bool orange; };
    const InputFrame frames[]{
        {WM_SETFOCUS, 0, 0, false},
        {WM_KEYDOWN, VK_SPACE, 0, true},
        {WM_KEYDOWN, VK_SPACE, repeat, true},
        {WM_KILLFOCUS, 0, 0, true},
        {WM_KEYDOWN, VK_SPACE, 0, true},
        {WM_SETFOCUS, 0, 0, true},
        {WM_KEYDOWN, VK_SPACE, repeat, true},
        {WM_KEYDOWN, VK_SPACE, 0, false},
        {WM_KEYUP, VK_SPACE, 0, false},
        {WM_KEYDOWN, VK_SPACE, 0, true},
    };
    for (const auto& frame : frames) {
        scene.keys.begin_frame();
        scene.keys.observe_windows_message(frame.message, frame.key, frame.flags);
        scene.consume_input();
        gpu.begin();
        rectangle.draw(gpu.list.p, view, edge, edge, static_cast<LONG>(expected_left + 2),
                       fixture_draws(scene.alternate));
        gpu.barrier(target.p, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
        gpu.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        gpu.barrier(target.p, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        gpu.submit();
        gpu.wait();

        const D3D12_RANGE read{0, static_cast<SIZE_T>(bytes)};
        void* mapped = nullptr;
        check(readback->Map(0, &read, &mapped), "Map readback buffer");
        const auto* pixels = static_cast<const unsigned char*>(mapped);
        bool right = true;
        for (UINT y = 0; y < edge; ++y) {
            for (UINT x = 0; x < edge; ++x) {
                const auto* rgba = pixels + layout.Offset + UINT64{y} * layout.Footprint.RowPitch + 4 * x;
                const bool inside = x >= expected_left && x < expected_left + 4 && y >= 2 && y < 6;
                const bool color_ok = !inside ? (rgba[0] == 0 && rgba[1] == 0 && rgba[2] == 0)
                    : (frame.orange && x >= expected_left + 2) ? (rgba[0] == 255 && (rgba[1] == 127 || rgba[1] == 128) && rgba[2] == 0)
                    : (rgba[0] == 0 && rgba[1] == 255 && rgba[2] == 255);
                if (right && (!color_ok || rgba[3] != 255)) {
                    std::fprintf(stderr, "Unexpected pixel at (%u,%u): %u,%u,%u,%u\n",
                        x, y, unsigned(rgba[0]), unsigned(rgba[1]), unsigned(rgba[2]), unsigned(rgba[3]));
                    right = false;
                }
            }
        }
        const D3D12_RANGE no_write{0, 0};
        readback->Unmap(0, &no_write);
        if (!right) throw Failure{"Compare all synthetic frame pixels", E_FAIL};
    }
    std::puts("PASS: D3D12 WARP verified every pixel across ten synthetic input frames");
    return 0;
}

constexpr LONG width = 640, height = 360;
bool redraw = true;
Scene window_scene;

LRESULT CALLBACK window_proc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    window_scene.keys.observe_windows_message(msg, w, l);
    if (msg == WM_KEYDOWN && w == VK_ESCAPE) {
        DestroyWindow(window);
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        BeginPaint(window, &ps);
        EndPaint(window, &ps);
        redraw = true;
        return 0;
    }
    if (msg == WM_SIZE) redraw = true;
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}

int package_test(const wchar_t* root, UINT expected_left) {
    vi::GuestFs fs;
    DWORD result = fs.open(root);
    if (result != ERROR_SUCCESS) throw Failure{"Open fixture package", HRESULT_FROM_WIN32(result)};
    std::vector<unsigned char> data;
    result = fs.read(L"G:\\rect.vi", vi::rect_packet_size, data);
    if (result != ERROR_SUCCESS) throw Failure{"Read G: fixture packet", HRESULT_FROM_WIN32(result)};
    return self_test(data.data(), data.size(), expected_left);
}

int window_test(bool warp) {
    const auto triangles = require_fixture_geometry(vi::center_rect_packet.data(), vi::center_rect_packet.size());
    Gpu gpu(warp);
    RectanglePipeline rectangle(gpu.device.p, triangles);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = L"ProjectVI-D3D12-demo";
    cls.lpfnWndProc = window_proc;
    cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    check_win(RegisterClassW(&cls) != 0, "RegisterClassW");
    constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rect{0, 0, width, height};
    check_win(AdjustWindowRect(&rect, style, FALSE) != 0, "AdjustWindowRect");
    HWND window = CreateWindowExW(0, cls.lpszClassName, L"Project VI | Space: color | Esc: exit",
                                  style, CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                  rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
    check_win(window != nullptr, "CreateWindowExW");
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width;
    desc.Height = height;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Com<IDXGISwapChain1> first;
    Com<IDXGISwapChain3> swap;
    check(gpu.factory->CreateSwapChainForHwnd(gpu.queue.p, window, &desc, nullptr,
                                             nullptr, first.put()), "CreateSwapChainForHwnd");
    check(first->QueryInterface(IID_PPV_ARGS(swap.put())), "Query IDXGISwapChain3");
    check(gpu.factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER), "Disable Alt+Enter");
    Com<ID3D12DescriptorHeap> heap;
    gpu.views(heap, desc.BufferCount);
    std::array<Com<ID3D12Resource>, 2> targets;
    auto view = heap->GetCPUDescriptorHandleForHeapStart();
    const UINT stride = gpu.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 2> handles{};
    for (UINT i = 0; i < targets.size(); ++i) {
        check(swap->GetBuffer(i, IID_PPV_ARGS(targets[i].put())), "Get swap-chain buffer");
        handles[i] = view;
        gpu.device->CreateRenderTargetView(targets[i].p, nullptr, view);
        view.ptr += stride;
    }
    ShowWindow(window, SW_SHOWNORMAL);
    MSG message{};
    for (;;) {
        window_scene.keys.begin_frame();
        const BOOL status = GetMessageW(&message, nullptr, 0, 0);
        check_win(status != -1, "GetMessageW");
        if (status == 0) return 0;
        TranslateMessage(&message);
        DispatchMessageW(&message);
        if (window_scene.consume_input()) redraw = true;
        if (!redraw || !IsWindow(window) || IsIconic(window)) continue;
        redraw = false;
        const UINT i = swap->GetCurrentBackBufferIndex();
        if (i >= targets.size()) throw Failure{"Swap-chain buffer index", E_FAIL};
        gpu.begin();
        gpu.barrier(targets[i].p, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        rectangle.draw(gpu.list.p, handles[i], width, height, width / 2,
                       fixture_draws(window_scene.alternate));
        gpu.barrier(targets[i].p, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        gpu.submit();
        check(swap->Present(1, 0), "Present");
        gpu.wait();
    }
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 1) return window_test(false);
        if (argc == 2 && std::wcscmp(argv[1], L"--warp") == 0) return window_test(true);
        if (argc == 2 && std::wcscmp(argv[1], L"--self-test") == 0)
            return self_test(vi::center_rect_packet.data(), vi::center_rect_packet.size());
        if (argc == 3 && std::wcscmp(argv[1], L"--package-test") == 0)
            return package_test(argv[2], 2);
        if (argc == 4 && std::wcscmp(argv[1], L"--package-test") == 0 &&
            std::wcscmp(argv[3], L"--expect-shifted") == 0)
            return package_test(argv[2], 4);
        std::fputs("usage: vi-demo [--warp | --self-test | --package-test <fixture-folder> [--expect-shifted]]\n", stderr);
        return 2;
    } catch (const Failure& error) {
        std::fprintf(stderr, "%s failed (0x%08lx)\n", error.operation,
                     static_cast<unsigned long>(static_cast<DWORD>(error.code)));
        return 1;
    }
}
