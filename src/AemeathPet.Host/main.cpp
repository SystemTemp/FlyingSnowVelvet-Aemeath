#include "Aemeath/Application/DesktopApp.h"

#include <windows.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    Aemeath::Application::DesktopApp app;
    return app.Run(instance);
}
