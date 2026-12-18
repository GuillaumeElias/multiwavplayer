// Window, Direct3D 11 and Dear ImGui setup. The application itself is in PlayerWindow.

#include "PlayerWindow.h"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include <windows.h>
#include <shellapi.h>
#include <d3d11.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND windowHandle, UINT message, WPARAM wParam, LPARAM lParam);

static ID3D11Device* direct3DDevice = NULL;
static ID3D11DeviceContext* deviceContext = NULL;
static IDXGISwapChain* swapChain = NULL;
static ID3D11RenderTargetView* renderTargetView = NULL;
static bool swapChainOccluded = false;
static UINT pendingResizeWidth = 0;
static UINT pendingResizeHeight = 0;
static std::wstring droppedFilePath;

static void CreateRenderTarget()
{
    ID3D11Texture2D* backBuffer = NULL;
    swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    direct3DDevice->CreateRenderTargetView(backBuffer, NULL, &renderTargetView);
    backBuffer->Release();
}

static void CleanupRenderTarget()
{
    if (renderTargetView != NULL)
    {
        renderTargetView->Release();
        renderTargetView = NULL;
    }
}

static bool CreateDeviceD3D(HWND windowHandle)
{
    DXGI_SWAP_CHAIN_DESC swapChainDescription;
    ZeroMemory(&swapChainDescription, sizeof(swapChainDescription));
    swapChainDescription.BufferCount = 2;
    swapChainDescription.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDescription.BufferDesc.RefreshRate.Numerator = 60;
    swapChainDescription.BufferDesc.RefreshRate.Denominator = 1;
    swapChainDescription.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    swapChainDescription.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDescription.OutputWindow = windowHandle;
    swapChainDescription.SampleDesc.Count = 1;
    swapChainDescription.Windowed = TRUE;
    swapChainDescription.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL featureLevels[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL obtainedFeatureLevel;
    HRESULT result = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, featureLevels, 2,
                                                   D3D11_SDK_VERSION, &swapChainDescription, &swapChain,
                                                   &direct3DDevice, &obtainedFeatureLevel, &deviceContext);
    if (result == DXGI_ERROR_UNSUPPORTED)
    {
        // No suitable graphics card: use the software renderer.
        result = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, featureLevels, 2,
                                               D3D11_SDK_VERSION, &swapChainDescription, &swapChain,
                                               &direct3DDevice, &obtainedFeatureLevel, &deviceContext);
    }
    if (result != S_OK)
    {
        return false;
    }

    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (swapChain != NULL)
    {
        swapChain->Release();
        swapChain = NULL;
    }
    if (deviceContext != NULL)
    {
        deviceContext->Release();
        deviceContext = NULL;
    }
    if (direct3DDevice != NULL)
    {
        direct3DDevice->Release();
        direct3DDevice = NULL;
    }
}

static LRESULT WINAPI WindowProcedure(HWND windowHandle, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(windowHandle, message, wParam, lParam))
    {
        return TRUE;
    }

    switch (message)
    {
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED)
        {
            return 0;
        }
        pendingResizeWidth = (UINT)LOWORD(lParam);
        pendingResizeHeight = (UINT)HIWORD(lParam);
        return 0;

    case WM_DROPFILES:
    {
        HDROP dropHandle = (HDROP)wParam;
        wchar_t path[4096];
        if (DragQueryFileW(dropHandle, 0, path, sizeof(path) / sizeof(path[0])) > 0)
        {
            droppedFilePath = path;
        }
        DragFinish(dropHandle);
        return 0;
    }

    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU)
        {
            return 0;   // Disable the ALT application menu
        }
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(windowHandle, message, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previousInstance, PWSTR commandLine, int showCommand)
{
    (void)previousInstance;
    (void)commandLine;
    (void)showCommand;

    ImGui_ImplWin32_EnableDpiAwareness();
    POINT origin = { 0, 0 };
    float dpiScale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY));

    WNDCLASSEXW windowClass;
    ZeroMemory(&windowClass, sizeof(windowClass));
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_CLASSDC;
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursor(NULL, IDC_ARROW);
    windowClass.hIcon = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                          GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    windowClass.hIconSm = (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    windowClass.lpszClassName = L"MultiWavPlayerWindow";
    RegisterClassExW(&windowClass);

    HWND windowHandle = CreateWindowW(windowClass.lpszClassName, L"MultiWav Player", WS_OVERLAPPEDWINDOW,
                                      100, 100, (int)(1280 * dpiScale), (int)(800 * dpiScale),
                                      NULL, NULL, instance, NULL);

    if (CreateDeviceD3D(windowHandle) == false)
    {
        CleanupDeviceD3D();
        UnregisterClassW(windowClass.lpszClassName, instance);
        MessageBoxW(NULL, L"Cannot initialize Direct3D 11.", L"MultiWav Player", MB_ICONERROR);
        return 1;
    }

    ShowWindow(windowHandle, SW_SHOWDEFAULT);
    UpdateWindow(windowHandle);
    DragAcceptFiles(windowHandle, TRUE);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = NULL;   // Do not write imgui.ini: the program leaves no files behind
    io.LogFilename = NULL;

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.FrameRounding = 2.0f;
    style.GrabMinSize = 12.0f;
    style.ScaleAllSizes(dpiScale);

    const char* systemFontPath = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (GetFileAttributesA(systemFontPath) != INVALID_FILE_ATTRIBUTES)
    {
        io.Fonts->AddFontFromFileTTF(systemFontPath, 16.0f * dpiScale);
    }
    else
    {
        ImFontConfig fontConfig;
        fontConfig.SizePixels = 13.0f * dpiScale;
        io.Fonts->AddFontDefault(&fontConfig);
    }

    ImGui_ImplWin32_Init(windowHandle);
    ImGui_ImplDX11_Init(direct3DDevice, deviceContext);

    PlayerWindow playerWindow;
    playerWindow.SetOwnerWindow(windowHandle);
    playerWindow.SetUiScale(dpiScale);

    // A file can also be given on the command line (or by dropping it on the .exe).
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (arguments != NULL)
    {
        if (argumentCount > 1)
        {
            playerWindow.OpenFile(arguments[1]);
        }
        LocalFree(arguments);
    }

    const float clearColor[4] = { 0.10f, 0.10f, 0.11f, 1.0f };
    bool done = false;
    while (done == false)
    {
        MSG message;
        while (PeekMessageW(&message, NULL, 0U, 0U, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT)
            {
                done = true;
            }
        }
        if (done)
        {
            break;
        }

        // Window hidden or minimized: don't render.
        if (swapChainOccluded && swapChain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED)
        {
            Sleep(10);
            continue;
        }
        swapChainOccluded = false;

        if (pendingResizeWidth != 0 && pendingResizeHeight != 0)
        {
            CleanupRenderTarget();
            swapChain->ResizeBuffers(0, pendingResizeWidth, pendingResizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            pendingResizeWidth = 0;
            pendingResizeHeight = 0;
            CreateRenderTarget();
        }

        if (droppedFilePath.empty() == false)
        {
            playerWindow.OpenFile(droppedFilePath);
            droppedFilePath.clear();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        playerWindow.Draw();

        ImGui::Render();
        deviceContext->OMSetRenderTargets(1, &renderTargetView, NULL);
        deviceContext->ClearRenderTargetView(renderTargetView, clearColor);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        HRESULT presentResult = swapChain->Present(1, 0);   // 1 = wait for vertical sync
        swapChainOccluded = (presentResult == DXGI_STATUS_OCCLUDED);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    CleanupDeviceD3D();
    DestroyWindow(windowHandle);
    UnregisterClassW(windowClass.lpszClassName, instance);
    return 0;
}
