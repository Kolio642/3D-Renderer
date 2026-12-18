#include "RenderApp.h"

int main()
{
    RenderApp app;

    if (app.Initialize())
    {
        app.Run();
    }

    return 0;
}