//--------------------------------------------------------------------------------------
// File: TitleScene.cpp
// Author: HEIN SOE KHANT
//--------------------------------------------------------------------------------------
#include "pch.h"
#include "TitleScene.h"
#include "../SceneFileHelper.h"
#include "Combat/CombatAudioHelper.h"
#include "Common/PlayerProfile.h"
#include "Factory/ActorFactory.h"
#include "Framework/GameConstants.h"
#include "../../External/Engine/Camera/CameraController.h"
#include "../../External/Engine/Camera/DebugCameraMode.h"
#include "../../External/Engine/Camera/ManualCameraMode.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Common/json.hpp"
#include "../../External/Engine/Components/AnimatorComponent.h"
#include "../../External/Engine/Components/LightComponent.h"
#include "Components/SceneStateSwitcherComponent.h"
#include "../../External/Engine/Components/TransformComponent.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Message/Messenger.h"
#include "../../External/Engine/System/AudioSystem.h"
#include "../../External/Engine/System/SceneRenderer.h"
#include "../../External/Engine/Factory/ComponentFactory.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/ImGui/imgui.h"
#include "../../External/Engine/ImGui/ImGuizmo.h"
#include "../../External/Engine/Scene/SceneManager.h"
#include <DirectXMath.h>
#include <Windows.h>

using namespace DirectX;

namespace HEIN
{
void TitleScene::OnEnter(GameContext& gameContext)
{
    HEIN::SceneWorldConfig worldConfig;
    worldConfig.shadowMapWidth = GameConstants::Shadow::DefaultMapWidth;
    worldConfig.shadowMapHeight = GameConstants::Shadow::DefaultMapHeight;
    worldConfig.enablePhysicsAndDamage = false;
    worldConfig.enablePostProcess = true;
    worldConfig.enableSkybox = true;
    worldConfig.resetAudioOnEnter = false;
    worldConfig.resetMessengerOnEnter = false;
    worldConfig.skyboxTexturePath = L"Resources/Textures/cloudyskybox.dds";
    m_sceneWorld.Initialize(gameContext, worldConfig);

    // Viewport & Projection Matrix
    D3D11_VIEWPORT viewport = gameContext.deviceResources.GetScreenViewport();
    float aspectRatio = (viewport.Height > 0.0f) ? (static_cast<float>(viewport.Width) / static_cast<float>(viewport.Height)) : 1.777f;
    m_proj = SimpleMath::Matrix::CreatePerspectiveFieldOfView(DirectX::XMConvertToRadians(GameConstants::Camera::DefaultFovDegrees), aspectRatio, GameConstants::Camera::NearClipPlane, GameConstants::Camera::FarClipPlane);

    // Initialize Component Factory and register all game components for reflection/deserialization
    HEIN::ComponentFactory::Initialize();
    HEIN::ActorFactory::RegisterGameComponents();

    bool isEditorVisible = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());
    gameContext.gameViewport = isEditorVisible
        ? m_debugDisplay->GetDebugUI().GetGameViewport(gameContext)
        : gameContext.deviceResources.GetScreenViewport();
    HEIN::UIComponent::SetActiveUIViewport(gameContext.gameViewport);

    // Auto-load last saved title scene changes if available
    bool hasAutoSave = false;
    nlohmann::json j;
    const std::vector<std::string> candidates = {
        "Resources/Data/TitleScene.json",
        "Resources/Data/TitleAutoSave.json"
    };
    if (SceneFileHelper::LoadJSONFromCandidates(candidates, j) && j.contains("Actors") && !j["Actors"].empty())
    {
        m_actorManager.ClearAllActors();
        m_actorManager.Deserialize(j);
        m_actorManager.InitializeAfterDeserialize(gameContext);
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            if (pair.second)
            {
                pair.second->Start();
            }
        }
        hasAutoSave = true;
    }

    if (!hasAutoSave)
    {
        // Setup Camera Actor
        HEIN::Actor* cameraActor = m_actorManager.CreateActor(L"TitleCamera");
        m_cameraID = cameraActor->GetID();
        cameraActor->AddComponent<HEIN::TransformComponent>();
        m_cameraController = cameraActor->AddComponent<HEIN::CameraController>();
        cameraActor->Start();

        // Centered coordinates
        float screenW = viewport.Width;
        float screenH = viewport.Height;
        float btnW = 280.0f;
        float btnH = 64.0f;
        float btnX = (screenW - btnW) * 0.5f;
        float startBtnY = screenH * 0.55f;
        float exitBtnY = startBtnY + btnH + 24.0f;

        // Dynamically resolve default font from discovered assets on disk
        std::wstring defaultFontPath = L"";
        const auto discoveredFonts = HEIN::UIComponent::GetDiscoveredFontPaths();
        for (const auto& fontPath : discoveredFonts)
        {
            if (fontPath.find(L"ITZorak") != std::wstring::npos)
            {
                defaultFontPath = fontPath;
                break;
            }
        }
        if (defaultFontPath.empty() && !discoveredFonts.empty())
        {
            defaultFontPath = discoveredFonts.front();
        }
        const std::string fontPathUtf8 = defaultFontPath.empty() ? std::string("Resources/Font/Cinzel-Bold.spritefont") : HEIN::StringUtils::ToString(defaultFontPath);

        // Setup Title Logo / Banner Text Element
        HEIN::Actor* titleActor = m_actorManager.CreateActor(L"TitleBanner");
        titleActor->AddComponent<HEIN::TransformComponent>();
        auto* titleComp = titleActor->AddComponent<HEIN::UIComponent>();
        {
            auto& elem = titleComp->AddText("TitleBanner", SimpleMath::Vector2(screenW * 0.38f, screenH * 0.20f), "D U A L", 1.35f);
            elem.layout.size = SimpleMath::Vector2(300.0f, 80.0f);
            elem.layout.fontPath = fontPathUtf8;
            if (auto* txt = std::get_if<HEIN::UITextData>(&elem.data))
            {
                txt->color = SimpleMath::Vector4(0.95f, 0.98f, 1.0f, 1.0f);
            }
        }
        titleActor->Start();

        // Setup Subtitle Text Element
        HEIN::Actor* subtitleActor = m_actorManager.CreateActor(L"Subtitle");
        subtitleActor->AddComponent<HEIN::TransformComponent>();
        auto* subtitleComp = subtitleActor->AddComponent<HEIN::UIComponent>();
        {
            auto& elem = subtitleComp->AddText("Subtitle", SimpleMath::Vector2(screenW * 0.37f, screenH * 0.30f), "Action Combat RPG System", 0.65f);
            elem.layout.size = SimpleMath::Vector2(320.0f, 40.0f);
            elem.layout.fontPath = fontPathUtf8;
            if (auto* txt = std::get_if<HEIN::UITextData>(&elem.data))
            {
                txt->color = SimpleMath::Vector4(0.7f, 0.8f, 0.95f, 0.9f);
            }
        }
        subtitleActor->Start();

        // Setup Start Game Button Actor
        HEIN::Actor* startButtonActor = m_actorManager.CreateActor(L"StartButton");
        m_startButtonID = startButtonActor->GetID();
        startButtonActor->AddComponent<HEIN::TransformComponent>();
        m_startButton = startButtonActor->AddComponent<HEIN::UIComponent>();
        {
            auto& elem = m_startButton->AddButton("StartGame", SimpleMath::Vector2(btnX, startBtnY), SimpleMath::Vector2(btnW, btnH), "START GAME");
            elem.layout.actionId = "StartGame";
            elem.layout.fontPath = fontPathUtf8;
            if (auto* btn = std::get_if<HEIN::UIButtonData>(&elem.data))
            {
                btn->fontScale = 0.85f;
                btn->drawBackgroundBox = false;
                btn->useOrnamentalGlow = true;
            }
        }
        startButtonActor->Start();

        // Setup Exit Game Button Actor
        HEIN::Actor* exitButtonActor = m_actorManager.CreateActor(L"ExitButton");
        m_exitButtonID = exitButtonActor->GetID();
        exitButtonActor->AddComponent<HEIN::TransformComponent>();
        m_exitButton = exitButtonActor->AddComponent<HEIN::UIComponent>();
        {
            auto& elem = m_exitButton->AddButton("ExitGame", SimpleMath::Vector2(btnX, exitBtnY), SimpleMath::Vector2(btnW, btnH), "QUIT GAME");
            elem.layout.actionId = "ExitGame";
            elem.layout.fontPath = fontPathUtf8;
            if (auto* btn = std::get_if<HEIN::UIButtonData>(&elem.data))
            {
                btn->fontScale = 0.85f;
                btn->drawBackgroundBox = false;
                btn->useOrnamentalGlow = true;
            }
        }
        exitButtonActor->Start();
    }

    // Rebind UI buttons via semantic ActionId (with legacy actor-name fallback) and discover the scene camera by component.
    auto findSceneCameraActor = [&]() -> HEIN::Actor*
    {
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            if (pair.second && pair.second->GetComponent<HEIN::CameraController>())
            {
                return pair.second.get();
            }
        }
        return m_actorManager.GetActorByName(L"TitleCamera");
    };
    auto startAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "StartGame", L"StartButton");
    RegisterDualAudioPresets();
    if (startAct)
    {
        m_startButtonID = startAct->GetID();
        m_startButton = startAct->GetComponent<UIComponent>();
        if (!startAct->GetComponent<SoundComponent>())
        {
            auto* sfx = startAct->AddComponent<SoundComponent>();
            sfx->ApplyPreset("UIButton");
        }
    }
    auto trainingAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "StartTraining", L"TrainingButton");
    if (!trainingAct && m_startButton)
    {
        // Auto-create a matching stylized TRAINING button if an older TitleScene.json lacks one.
        trainingAct = m_actorManager.CreateActor(L"TrainingButton");
        trainingAct->AddComponent<HEIN::TransformComponent>();
        auto* trainUi = trainingAct->AddComponent<HEIN::UIComponent>();
        const auto startPos = m_startButton->GetPrimaryPosition();
        auto& elem = trainUi->AddButton("StartTraining", SimpleMath::Vector2(startPos.x, startPos.y + 84.0f), SimpleMath::Vector2(260.0f, 64.0f), "TRAINING");
        elem.layout.actionId = "StartTraining";
        elem.layout.fontPath = "Resources/Font/Cinzel-Bold.spritefont";
        if (auto* btn = std::get_if<HEIN::UIButtonData>(&elem.data))
        {
            btn->fontScale = 0.83f;
            btn->drawBackgroundBox = false;
            btn->useOrnamentalGlow = true;
        }
        trainingAct->Start();
    }
    if (trainingAct)
    {
        m_trainingButtonID = trainingAct->GetID();
        m_trainingButton = trainingAct->GetComponent<UIComponent>();
        if (!trainingAct->GetComponent<SoundComponent>())
        {
            auto* sfx = trainingAct->AddComponent<SoundComponent>();
            sfx->ApplyPreset("UIButton");
        }
    }
    auto exitAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "ExitGame", L"ExitButton");
    if (exitAct)
    {
        m_exitButtonID = exitAct->GetID();
        m_exitButton = exitAct->GetComponent<UIComponent>();
        if (!exitAct->GetComponent<SoundComponent>())
        {
            auto* sfx = exitAct->AddComponent<SoundComponent>();
            sfx->ApplyPreset("UIButton");
        }
    }
    // Trigger title BGM via a SoundBank-backed SoundComponent cue instead of hardcoding a raw .wav path.
    SoundComponent* bgmSound = nullptr;
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        if (pair.second)
        {
            if (auto* sc = pair.second->GetComponent<SoundComponent>())
            {
                if (sc->HasCue("BGM_Intro"))
                {
                    bgmSound = sc;
                    break;
                }
            }
        }
    }
    if (!bgmSound)
    {
        if (auto* bgmActor = m_actorManager.CreateActor(L"TitleBGM"))
        {
            bgmSound = bgmActor->AddComponent<SoundComponent>();
            bgmSound->ApplyPreset("BGM");
        }
    }
    if (bgmSound)
    {
        bgmSound->PlayCue("BGM_Intro", 0.65f);
    }
    auto camAct = findSceneCameraActor();
    if (camAct)
    {
        m_cameraID = camAct->GetID();
        m_cameraController = camAct->GetComponent<HEIN::CameraController>();
        if (m_cameraController)
        {
            m_cameraController->RegisterCamera(
                HEIN::CameraType::Manual,
                []() { return std::make_unique<HEIN::ManualCameraMode>(); }
            );
            m_cameraController->RegisterCamera(
                HEIN::CameraType::Debug,
                []() { return std::make_unique<HEIN::DebugCameraMode>(); }
            );
            if (!m_cameraController->GetCurrentCameraType().has_value())
            {
                m_cameraController->SetFirstCamera(HEIN::CameraType::Manual);
            }
            gameContext.mainCamera = m_cameraController;
        }
    }
    gameContext.activeViewerActorID = 0;

    // Ensure Ghost mode and animation playback on Ghost model if present
    HEIN::Actor* ghostAct = m_actorManager.GetActorByName(L"Ghost");
    if (!ghostAct)
    {
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            if (pair.second)
            {
                if (const auto* model = pair.second->GetComponent<HEIN::SkinnedModelComponent>())
                {
                    if (model->IsGhostMode())
                    {
                        ghostAct = pair.second.get();
                        break;
                    }
                }
            }
        }
    }
    if (ghostAct)
    {
        if (auto* model = ghostAct->GetComponent<HEIN::SkinnedModelComponent>())
        {
            model->SetGhostMode(true);
        }
        if (auto* animator = ghostAct->GetComponent<HEIN::AnimatorComponent>())
        {
            if (!animator->HasIdleVariantConfigured() && animator->HasAnimation("Anim0"))
            {
                animator->ChangeAnimation("Anim0");
            }
        }
    }

    // Ensure Player diorama animation playback if present (unless driven by IdleVariant settings)
    HEIN::Actor* playerAct = m_actorManager.GetActorByName(L"Player");
    if (playerAct)
    {
        if (auto* animator = playerAct->GetComponent<HEIN::AnimatorComponent>())
        {
            if (!animator->HasIdleVariantConfigured() && animator->HasAnimation("Anim0"))
            {
                animator->ChangeAnimation("Anim0");
            }
        }
    }

    if (gameContext.isEditorApplication)
    {
        OpenEditor();
        m_isPlaying = false;
        gameContext.isEditorMode = true;
        gameContext.showColliders = true;
        gameContext.showUI = true;
    }
    else
    {
        m_debugDisplay.reset();
        m_isPlaying = true;
        gameContext.isEditorMode = false;
        gameContext.showColliders = false;
        gameContext.showUI = true;
    }

    // Ensure absolute mouse mode for title menu and ensure cursor is visible
#if HEIN_WITH_EDITOR
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
#endif
    ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
    Mouse::Get().SetMode(Mouse::MODE_ABSOLUTE);
    while (ShowCursor(TRUE) < 0);
}

void TitleScene::OpenEditor()
{
    if (!m_debugDisplay)
    {
        m_debugDisplay = std::make_unique<HEIN::DebugDisplayController>();
        m_debugDisplay->Initialize();
    }
}

void TitleScene::UnloadEditor(GameContext& gameContext)
{
    m_debugDisplay.reset();
    m_actorManager.ReleaseEditorResources();
    if (gameContext.debugCollisionRenderer != nullptr)
    {
        gameContext.debugCollisionRenderer->Clear();
    }
    gameContext.isEditorMode = false;
    gameContext.showColliders = false;
    gameContext.showUI = true;
    try
    {
        DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_ABSOLUTE);
    }
    catch (...) {}
}

void TitleScene::SaveScene(GameContext& /*gameContext*/)
{
    HEIN::AnimatorComponent::SaveAllLinkedStanceProfiles(m_actorManager);
    const std::string serializedStr = m_actorManager.Serialize().dump(4);
    SceneFileHelper::WriteTextToPaths(
        serializedStr,
        {
            SceneFileHelper::ResolveDataWritePath("TitleScene.json"),
            SceneFileHelper::ResolveDataWritePath("TitleAutoSave.json")
        }
    );
}

void TitleScene::OnExit(GameContext& gameContext)
{
    UnloadEditor(gameContext);
    m_sceneWorld.Shutdown(gameContext, 0.5f);
}

void TitleScene::Update(GameContext& gameContext)
{
    float deltaTime = static_cast<float>(gameContext.timer.GetElapsedSeconds());
    m_titlePulseTimer += deltaTime;

    // Keep mouse cursor visible and unlocked in absolute mode for title menu
#if HEIN_WITH_EDITOR
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
#endif
    ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
    Mouse::Get().SetMode(Mouse::MODE_ABSOLUTE);
    while (ShowCursor(TRUE) < 0);

    gameContext.actorManager = &m_actorManager;
    gameContext.shadowSystem = &m_shadowSystem;
    gameContext.postProcessSystem = &m_postProcessSystem;
    m_postProcessSystem.Update(deltaTime);

    bool isEditorVisible = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());
    gameContext.gameViewport = isEditorVisible
        ? m_debugDisplay->GetDebugUI().GetGameViewport(gameContext)
        : gameContext.deviceResources.GetScreenViewport();
    HEIN::UIComponent::SetActiveUIViewport(gameContext.gameViewport);

    if (gameContext.isEditorApplication && m_debugDisplay == nullptr)
    {
        if (HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::EditorToggle))
        {
            OpenEditor();
        }
    }

    if (m_debugDisplay != nullptr)
    {
        gameContext.isEditorMode = true;
        gameContext.showUI = m_debugDisplay->GetDebugUI().IsShowUIEnabled();

        // Update Debug Display / Editor UI
        m_debugDisplay->Update(gameContext, m_actorManager);

        HEIN::EditorAction uiAction = m_debugDisplay->GetUIAction();
        if (uiAction == HEIN::EditorAction::PlayPressed)
        {
            m_isPlaying = true;
            if (!gameContext.isEditorApplication)
            {
                UnloadEditor(gameContext);
            }
        }
        else if (!m_debugDisplay->isVisible())
        {
            m_isPlaying = true;
            if (!gameContext.isEditorApplication)
            {
                UnloadEditor(gameContext);
            }
        }
        else if (uiAction == HEIN::EditorAction::StopPressed)
        {
            m_isPlaying = false;
        }
        else if (uiAction == HEIN::EditorAction::LoadPressed)
        {
            nlohmann::json j;
            if (SceneFileHelper::OpenJSONFileDialog(gameContext.deviceResources.GetWindow(), j))
            {
                m_actorManager.ClearAllActors();
                m_actorManager.Deserialize(j);
                m_actorManager.InitializeAfterDeserialize(gameContext);
                for (const auto& pair : m_actorManager.GetAllActors())
                {
                    if (pair.second)
                    {
                        pair.second->Start();
                    }
                }

                auto startAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "StartGame", L"StartButton");
                if (startAct) { m_startButtonID = startAct->GetID(); m_startButton = startAct->GetComponent<HEIN::UIComponent>(); }
                auto trainingAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "StartTraining", L"TrainingButton");
                if (trainingAct) { m_trainingButtonID = trainingAct->GetID(); m_trainingButton = trainingAct->GetComponent<HEIN::UIComponent>(); }
                auto exitAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "ExitGame", L"ExitButton");
                if (exitAct) { m_exitButtonID = exitAct->GetID(); m_exitButton = exitAct->GetComponent<HEIN::UIComponent>(); }
                HEIN::Actor* camAct = nullptr;
                for (const auto& pair : m_actorManager.GetAllActors())
                {
                    if (pair.second && pair.second->GetComponent<HEIN::CameraController>())
                    {
                        camAct = pair.second.get();
                        break;
                    }
                }
                if (!camAct) camAct = m_actorManager.GetActorByName(L"TitleCamera");
                if (camAct)
                {
                    m_cameraID = camAct->GetID();
                    m_cameraController = camAct->GetComponent<HEIN::CameraController>();
                    if (m_cameraController)
                    {
                        m_cameraController->RegisterCamera(
                            HEIN::CameraType::Debug,
                            []() { return std::make_unique<HEIN::DebugCameraMode>(); }
                        );
                        m_cameraController->SetFirstCamera(HEIN::CameraType::Debug);
                        gameContext.mainCamera = m_cameraController;
                    }
                }
                m_isPlaying = false;
            }
        }
        else if (uiAction == HEIN::EditorAction::NewScenePressed)
        {
            gameContext.mainCamera = nullptr;
            m_actorManager.ClearAllActors();
            m_startButtonID = HEIN::INVALID_ACTOR_ID;
            m_trainingButtonID = HEIN::INVALID_ACTOR_ID;
            m_exitButtonID = HEIN::INVALID_ACTOR_ID;
            m_cameraID = HEIN::INVALID_ACTOR_ID;
            m_startButton = nullptr;
            m_trainingButton = nullptr;
            m_exitButton = nullptr;
            m_cameraController = nullptr;
        }
        else if (uiAction == HEIN::EditorAction::SavePressed)
        {
            HEIN::AnimatorComponent::SaveAllLinkedStanceProfiles(m_actorManager);
            const std::string serializedStr = m_actorManager.Serialize().dump(4);
            SceneFileHelper::SaveJSONFileDialog(
                gameContext.deviceResources.GetWindow(),
                serializedStr,
                {
                    SceneFileHelper::ResolveDataWritePath("TitleScene.json"),
                    SceneFileHelper::ResolveDataWritePath("TitleAutoSave.json")
                }
            );
        }
        else if (uiAction == HEIN::EditorAction::AutoSavePressed)
        {
            HEIN::AnimatorComponent::SaveAllLinkedStanceProfiles(m_actorManager);
            const std::string serializedStr = m_actorManager.Serialize().dump(4);
            SceneFileHelper::WriteTextToPaths(
                serializedStr,
                {
                    SceneFileHelper::ResolveDataWritePath("TitleScene.json"),
                    SceneFileHelper::ResolveDataWritePath("TitleAutoSave.json")
                }
            );
        }
        else if (uiAction == HEIN::EditorAction::CreateStagePressed)
        {
            HEIN::ActorID stageID = HEIN::ActorFactory::CreateStage(m_actorManager, gameContext);
            if (m_debugDisplay != nullptr && stageID != HEIN::INVALID_ACTOR_ID)
            {
                m_debugDisplay->GetDebugUI().SetSelectedActor(m_actorManager.GetActor(stageID));
            }
        }
    }
    else
    {
        gameContext.isEditorMode = false;
        gameContext.showColliders = false;
        gameContext.showUI = true;
    }

    // Manual save only: Scene saving occurs exclusively when clicking Save/AutoSave button in editor UI

    // Safely sync button and camera pointers from ActorManager handles
    HEIN::Actor* startActor = m_actorManager.GetActor(m_startButtonID);
    if (!startActor)
    {
        startActor = HEIN::UIComponent::FindActorByActionId(m_actorManager, "StartGame", L"StartButton");
        if (startActor) m_startButtonID = startActor->GetID();
    }
    m_startButton = startActor ? startActor->GetComponent<HEIN::UIComponent>() : nullptr;

    HEIN::Actor* trainingActor = m_actorManager.GetActor(m_trainingButtonID);
    if (!trainingActor)
    {
        trainingActor = HEIN::UIComponent::FindActorByActionId(m_actorManager, "StartTraining", L"TrainingButton");
        if (trainingActor) m_trainingButtonID = trainingActor->GetID();
    }
    m_trainingButton = trainingActor ? trainingActor->GetComponent<HEIN::UIComponent>() : nullptr;

    HEIN::Actor* exitActor = m_actorManager.GetActor(m_exitButtonID);
    if (!exitActor)
    {
        exitActor = HEIN::UIComponent::FindActorByActionId(m_actorManager, "ExitGame", L"ExitButton");
        if (exitActor) m_exitButtonID = exitActor->GetID();
    }
    m_exitButton = exitActor ? exitActor->GetComponent<HEIN::UIComponent>() : nullptr;

    HEIN::Actor* camActor = m_actorManager.GetActor(m_cameraID);
    if (!camActor)
    {
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            if (pair.second && pair.second->GetComponent<HEIN::CameraController>())
            {
                camActor = pair.second.get();
                break;
            }
        }
        if (!camActor) camActor = m_actorManager.GetActorByName(L"TitleCamera");
        if (camActor) m_cameraID = camActor->GetID();
    }
    m_cameraController = camActor ? camActor->GetComponent<HEIN::CameraController>() : nullptr;
    gameContext.mainCamera = m_cameraController;

    // Sync generic state switchers with Play/Editor state so random-time toggling pauses while editing.
    for (HEIN::SceneStateSwitcherComponent* switcher : m_actorManager.GetActiveComponents<HEIN::SceneStateSwitcherComponent>())
    {
        if (switcher)
        {
            switcher->SetSimulationActive(m_isPlaying);
        }
    }

    // Update all UI and actors
    m_actorManager.UpdateAll(deltaTime);
    m_actorManager.UpdateAllHierarchies();

    // Check Start Button ONLY when playing in game mode (NOT in editor mode). Keyboard shortcuts, if any, are configured on the button itself.
    bool isEditorMode = !m_isPlaying;
    if (!isEditorMode)
    {
        bool isTransitioning = (gameContext.sceneManager != nullptr && gameContext.sceneManager->IsTransitioning());
        bool startPressed = !isTransitioning && gameContext.showUI &&
            (m_startButton && m_startButton->IsAnyButtonClicked());
        bool trainingPressed = !isTransitioning && gameContext.showUI &&
            (m_trainingButton && m_trainingButton->IsAnyButtonClicked());

        if (trainingPressed)
        {
            if (gameContext.sceneManager)
            {
                gameContext.sceneManager->LoadScene("TutorialScene");
                return;
            }
        }

        if (startPressed)
        {
            if (gameContext.sceneManager)
            {
                // Send first-time players into the White-Space Training Ground; returning players go straight to GameScene.
                const std::string nextScene = PlayerProfile::HasCompletedTutorial() ? "GameScene" : "TutorialScene";
                gameContext.sceneManager->LoadScene(nextScene);
                return;
            }
        }

        // Check Exit Button or Escape key (Escape only quits in Debug builds)
        bool exitPressed = (gameContext.showUI && m_exitButton && m_exitButton->IsAnyButtonClicked());
#ifdef _DEBUG
        if (HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Escape)) exitPressed = true;
#endif
        if (exitPressed)
        {
            if (gameContext.isEditorApplication)
            {
                m_isPlaying = false;
            }
            else
            {
                PostQuitMessage(0);
            }
            return;
        }
    }

    // Clean up any destroyed actors safely at the end of update
    m_actorManager.CleanUpDestroyedActors();
}

void TitleScene::RenderShadowPhase(GameContext& gameContext, ID3D11DeviceContext* context)
{
    SceneShadowPassDesc shadowDesc;
    shadowDesc.actorManager = &m_actorManager;
    shadowDesc.shadowSystem = &m_shadowSystem;
    shadowDesc.cameraView = (m_cameraController != nullptr) ? m_cameraController->GetView() : DirectX::SimpleMath::Matrix::Identity;
    shadowDesc.cameraFov = (m_cameraController != nullptr) ? m_cameraController->GetFov() : (DirectX::XM_PI / 4.0f);
    shadowDesc.skipRenderIfNoCaster = false;
    SceneRenderer::RenderShadowPass(gameContext, context, shadowDesc);
}

void TitleScene::Render(GameContext& gameContext)
{
    ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
    SimpleMath::Matrix view = SimpleMath::Matrix::Identity;

    bool isEditorVisible = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());

    if (m_cameraController != nullptr && m_actorManager.HasActor(m_cameraID))
    {
        view = m_cameraController->GetView();
        D3D11_VIEWPORT activeVp = isEditorVisible
            ? m_debugDisplay->GetDebugUI().GetGameViewport(gameContext)
            : gameContext.deviceResources.GetScreenViewport();
        if (activeVp.Height > 0.0f)
        {
            float aspectRatio = static_cast<float>(activeVp.Width) / static_cast<float>(activeVp.Height);
            m_proj = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(m_cameraController->GetFov(), aspectRatio, 0.1f, 5000.0f);
        }
    }

    gameContext.actorManager = &m_actorManager;
    gameContext.shadowSystem = &m_shadowSystem;
    gameContext.postProcessSystem = &m_postProcessSystem;

    gameContext.gameViewport = isEditorVisible
        ? m_debugDisplay->GetDebugUI().GetGameViewport(gameContext)
        : gameContext.deviceResources.GetScreenViewport();
    HEIN::UIComponent::SetActiveUIViewport(gameContext.gameViewport);
    gameContext.isEditorMode = isEditorVisible || !m_isPlaying;

    // Shadow Depth Map Pass
    RenderShadowPhase(gameContext, context);

    if (isEditorVisible)
    {
        // In Editor Mode: DebugDisplayController orchestrates SceneViewOnly, GameViewOnly, or SplitSideBySide
        m_debugDisplay->Render(gameContext, m_actorManager, m_skybox.get(), view, m_proj);
    }
    else
    {
        // In Full-Screen Game Mode:
        gameContext.isSceneViewPass = false;
        gameContext.showUI = (m_debugDisplay != nullptr) ? m_debugDisplay->GetDebugUI().IsShowUIEnabled() : true;
        gameContext.showColliders = false;

        SceneMainPassDesc mainDesc;
        mainDesc.actorManager = &m_actorManager;
        mainDesc.shadowSystem = &m_shadowSystem;
        mainDesc.postProcessSystem = &m_postProcessSystem;
        mainDesc.hdrTarget = &m_postProcessSystem.GetStandaloneHDRTarget();
        mainDesc.skybox = m_skybox.get();
        mainDesc.outputRTV = gameContext.deviceResources.GetRenderTargetView();
        mainDesc.outputDSV = gameContext.deviceResources.GetDepthStencilView();
        mainDesc.viewport = gameContext.deviceResources.GetScreenViewport();
        mainDesc.view = view;
        mainDesc.proj = m_proj;
        mainDesc.bindOutputTargetWhenNoPostProcess = true;
        mainDesc.clearOutputRTVBeforePostProcess = true;
        mainDesc.draw2D = true;
        mainDesc.flushDebugCollision = false;
        SceneRenderer::RenderMainPass(gameContext, context, mainDesc);
    }
}
}