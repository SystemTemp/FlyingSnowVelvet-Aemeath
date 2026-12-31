#include "TestSupport.h"

#include "Aemeath/Dx/DxEngine.h"
#include "Aemeath/Dx/ImageCodec.h"
#include "Aemeath/Application/TetrisWindow.h"
#include "Aemeath/Core/Platform/UserPaths.h"
#include "Aemeath/Core/Platform/Utf8.h"

#include <windows.h>
#include <objbase.h>

#include <filesystem>

using namespace Aemeath::Dx;

namespace {
struct ComGuard {
    bool initialized = false;
    ComGuard() { initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)); }
    ~ComGuard() { if (initialized) CoUninitialize(); }
};
}

AE_TEST(Dx_GifAndPngDecode) {
    ComGuard com;
    const auto assets = Aemeath::Core::Platform::Utf8Path(AEM_TEST_ASSETS_DIR);
    DecodedImage gif;
    AE_EXPECT(DecodeImageFile(assets / "resc/GIF/MainAemeath/idle.gif", &gif));
    AE_EXPECT_EQ(gif.frames.size(), static_cast<std::size_t>(16));
    AE_EXPECT_EQ(gif.width, 200);
    AE_EXPECT_EQ(gif.height, 200);

    const auto png = assets / Aemeath::Core::Platform::Utf8Path("resc/GIF/SEanima/耶比_anima/0003.png");
    DecodedImage image;
    AE_EXPECT(DecodeImageFile(png, &image));
    AE_EXPECT_EQ(image.width, 512);
    AE_EXPECT_EQ(image.height, 512);
}

AE_TEST(Dx_MultiWindowRenderAndReadback) {
    ComGuard com;
    const auto assets = Aemeath::Core::Platform::Utf8Path(AEM_TEST_ASSETS_DIR);
    DxEngine engine;
    AE_EXPECT(engine.Initialize(300, 200, false));

    DxWindowDesc a;
    a.name = "pet-test"; a.x = 40; a.y = 40; a.width = 220; a.height = 200;
    a.layer = LayerMainPet;
    auto winA = engine.CreateDxWindow(a);
    AE_EXPECT(winA != nullptr);

    DxWindowDesc b;
    b.name = "overlay-test"; b.x = 60; b.y = 60; b.width = 320; b.height = 220;
    b.noActivate = true; b.clickThrough = true; b.layer = LayerParticle;
    auto winB = engine.CreateDxWindow(b);
    AE_EXPECT(winB != nullptr);

    engine.RegisterFont(assets / "resc/FRONTS/HarmonyOS_Sans_SC_Bold.ttf");
    auto sprite = engine.ResourceFromFile(assets / "resc/GIF/MainAemeath/idle.gif", 0);
    AE_EXPECT(sprite.has_value());

    DrawCanvas canvasA(220, 200);
    canvasA.GradientRect(10, 10, 200, 180, Color::Rgba(255, 140, 190, 180), Color::Rgba(80, 160, 255, 120), 210, 190, 20.0f);
    if (sprite) canvasA.Sprite(*sprite, 10, 10, 150, 150);
    canvasA.Text("飞行雪绒", 10, 160, 200, 30, 18.0f, Color::Rgba(255, 255, 255), 0x0004 | 0x1000, true);
    AE_EXPECT(winA->Render(canvasA));

    DrawCanvas canvasB(320, 220);
    canvasB.Ellipse(20, 20, 90, 90, Color::Rgba(255, 200, 230, 220), Color::Rgba(255, 255, 255), 2.0f);
    AE_EXPECT(winB->Render(canvasB));

    std::vector<std::uint8_t> pixels(220 * 200 * 4, 0);
    std::uint64_t written = 0;
    AE_EXPECT(fsdx_readback_rgba(engine.Runtime(), pixels.data(), pixels.size(), &written) == FSDX_STATUS_OK);
    bool nonZero = false;
    for (std::size_t i = 3; i < pixels.size(); i += 4) {
        if (pixels[i] > 0) { nonZero = true; break; }
    }
    AE_EXPECT(nonZero);

    engine.DestroyWindow(winB);
    engine.DestroyWindow(winA);
    engine.Shutdown();
}
