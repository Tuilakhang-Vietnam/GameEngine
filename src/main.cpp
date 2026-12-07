#include "Arguments.h"
#include "EmbeddedAssets.h"
#include "LuauRuntime.h"
#include "Physics.h"
#include "Players.h"
#include "Render.h"
#include "Scene.h"
#include "ViewModel.h"

#include "raylib.h"

#include <string>

int main(int argc, char **argv)
{
    const ge::Arguments arguments(argc, argv);
    if (arguments.HasHelp())
    {
        arguments.PrintHelp();
        return 0;
    }

    std::string error;
    if (!ge::PrepareEmbeddedAssets(error))
    {
        TraceLog(LOG_ERROR, "Failed to prepare embedded assets: %s", error.c_str());
        return 1;
    }

    Render render;
    if (!render.Initialize(arguments))
    {
        return 1;
    }

    ge::Scene scene;
    if (!scene.LoadMap("assets/maps/default.map", error))
    {
        TraceLog(LOG_ERROR, "Failed to load map: %s", error.c_str());
        render.Shutdown();
        return 1;
    }

    ge::ViewModel viewModel;
    if (!viewModel.Load("assets/models/v_m4.glb", error))
    {
        TraceLog(LOG_ERROR, "Failed to load viewmodel: %s", error.c_str());
        render.Shutdown();
        return 1;
    }
    if (!render.LoadSceneModels(scene))
    {
        viewModel.Unload();
        render.Shutdown();
        return 1;
    }

    ge::Players players;
    players.SetSpawn({0.0f, 2.0f, 0.0f});
    players.AddPlayer("Player1");
    ge::Physics physics(scene, players);
    ge::LuauRuntime runtime(scene, viewModel, players);
    if (!runtime.Initialize(error))
    {
        TraceLog(LOG_ERROR, "Failed to initialize Luau: %s", error.c_str());
        viewModel.Unload();
        render.Shutdown();
        return 1;
    }
    if (!runtime.RunAttachedScripts(error) ||
        !runtime.RunScript("src/lua/weapon.luau", nullptr, error))
    {
        TraceLog(LOG_ERROR, "%s", error.c_str());
        runtime.Shutdown();
        viewModel.Unload();
        render.Shutdown();
        return 1;
    }

    DisableCursor();
    while (!render.ShouldClose())
    {
        const float deltaTime = GetFrameTime();
        physics.Step(deltaTime);
        runtime.Update(deltaTime);

        const ge::SceneNode *cameraNode = scene.Camera();
        if (cameraNode == nullptr)
        {
            TraceLog(LOG_ERROR, "The loaded map lost its camera");
            break;
        }
        const Camera3D worldCamera = {
            cameraNode->position,
            cameraNode->target,
            cameraNode->up,
            cameraNode->fieldOfView,
            CAMERA_PERSPECTIVE
        };
        viewModel.Update(
            worldCamera,
            runtime.GetViewModelPositionOffset(),
            runtime.GetViewModelRotationOffset(),
            runtime.GetViewModelFieldOfView(),
            deltaTime
        );
        render.Draw(
            scene,
            viewModel,
            runtime.GetMagazineAmmo(),
            runtime.GetReserveAmmo(),
            runtime.IsHudVisible(),
            runtime.IsViewModelVisible()
        );
    }

    EnableCursor();
    runtime.Shutdown();
    viewModel.Unload();
    render.Shutdown();
    return 0;
}
