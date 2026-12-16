//--------------------------------------------------------------------------------------
// File: GameScene.cpp
// Author: HEIN SOE KHANT
//--------------------------------------------------------------------------------------
#include "pch.h"
#include "GameScene.h"
#include "../SceneFileHelper.h"
#include "Common/GameplayMessages.h"
#include "Combat/CombatAudioHelper.h"
#include "Components/PlayerInputComponent.h"
#include "Components/CombatStateMachineComponent.h"
#include "Components/ProjectileEmitterComponent.h"
#include "Components/ShockwaveEmitterComponent.h"
#include "Components/CharacterMovementComponent.h"
#include "Components/BehaviourTreeComponent.h"
#include "Components/PossessableComponent.h"
#include "Components/EquipmentLoadoutComponent.h"
#include "Components/ContextualHintComponent.h"
#include "Components/ScenePortalComponent.h"
#include "Components/InteractableSpawnerComponent.h"
#include "Components/PhasedEncounterComponent.h"
#include "BlackBoard/CombatBlackBoard.h"
#include "Factory/ActorFactory.h"
#include "Framework/GameConstants.h"
#include "../../../External/Engine/Common/SkeletonProfile.h"
#include "../../../External/Engine/Common/InputManager.h"
#include "../../../External/Engine/Camera/CameraController.h"
#include "../../../External/Engine/Camera/SpringCameraMode.h"
#include "../../../External/Engine/Camera/LockOnCameraMode.h"
#include "../../../External/Engine/Camera/CinematicMode.h"
#include "../../../External/Engine/Camera/TransitCameraMode.h"
#include "../../../External/Engine/Components/TransformComponent.h"
#include "Components/FactionComponent.h"
#include "../../../External/Engine/Components/AnimatorComponent.h"
#include "../../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../../External/Engine/Components/LightComponent.h"
#include "../../../External/Engine/Components/UIComponent.h"
#include "../../../External/Engine/FrameWork/GameContext.h"
#include "../../../External/Engine/Scene/SceneManager.h"
#include "../../../External/Engine/Components/SoundComponent.h"
#include "../../../External/Engine/System/AudioSystem.h"
#include "../../../External/Engine/System/SceneRenderer.h"
#include "../../../External/Engine/Components/ParticleComponent.h"
#include "Components/DamageDealerComponent.h"
#include "../../../External/Engine/Components/SocketAttachmentComponent.h"
#include "../../../External/Engine/Message/Messenger.h"
#include "../../../External/Engine/Components/RigidBodyComponent.h"
#include "../../../External/Engine/Components/ColliderComponent/CapsuleColliderComponent.h"
#include "../../../External/Engine/Components/ColliderComponent/AABBColliderComponent.h"
#include "../../../External/Engine/Components/ColliderComponent/TerrainColliderComponent.h"
#include "../../../External/Engine/Components/ColliderComponent/OBBColliderComponent.h"
#include "../../../External/Engine/Components/ColliderComponent/SphereColliderComponent.h"
#include "../../../External/Engine/Components/SkeletalColliderComponent.h"
#include "../../../External/Engine/Components/TerrainComponent.h"
#include "../../../External/Engine/Factory/ComponentFactory.h"
#include "Components/HealthComponent.h"
#include "../../../External/Engine/ImGui/imgui.h"
#include "../../../External/Engine/ImGui/ImGuizmo.h"
#include "../../../External/Engine/Common/Event.h"
#include "../../../External/Engine/Common/json.hpp"
#include <Windows.h>
#include <utility>
#include <cmath>

using namespace DirectX;

namespace HEIN
{
static bool IsActorGhostMode(HEIN::Actor* actor)
{
    if (!actor) return false;
    // FactionComponent is the sole gameplay authority for non-combat untargetable observer actors.
    if (const auto* faction = actor->GetComponent<HEIN::FactionComponent>())
    {
        if (!faction->IsTargetable() && faction->GetHostileMask() == 0u) return true;
    }
    return actor->GetActorType() == HEIN::ActorType::Ghost;
}

// --------------------------------------------------------------------------------------
// Lifecycle Transition: OnEnter
// --------------------------------------------------------------------------------------
void GameScene::OnEnter(GameContext& gameContext)
{
    RegisterDualAudioPresets();

    HEIN::SceneWorldConfig worldConfig;
    worldConfig.shadowMapWidth = GameConstants::Shadow::DefaultMapWidth;
    worldConfig.shadowMapHeight = GameConstants::Shadow::DefaultMapHeight;
    worldConfig.enablePhysicsAndDamage = true;
    worldConfig.enablePostProcess = true;
    worldConfig.enableSkybox = true;
    worldConfig.resetAudioOnEnter = true;
    worldConfig.resetMessengerOnEnter = true;
    worldConfig.skyboxTexturePath = m_sceneConfig.skyboxTexturePath;
    m_sceneWorld.Initialize(gameContext, worldConfig);

    gameContext.activeViewerActorID = m_playerID;

    // Reset all gameplay state flags
    m_isPlaying = true;
    m_possessionSystem.Reset();
    m_flowState = GameFlowState::Gameplay;
    m_flowTimer = 0.0f;
    m_hasPlayedIntro = false;
    m_retryButtonID = HEIN::INVALID_ACTOR_ID;
    m_gameOverBannerID = HEIN::INVALID_ACTOR_ID;
    m_gameManagerID = HEIN::INVALID_ACTOR_ID;
    m_isVictory = false;
    m_victoryTimer = 0.0f;
    m_isGameOver = false;
    m_gameOverTimer = 0.0f;
    m_victoryBannerID = HEIN::INVALID_ACTOR_ID;
    m_backToTitleButtonID = HEIN::INVALID_ACTOR_ID;
    m_playerID = HEIN::INVALID_ACTOR_ID;
    m_enemyID = HEIN::INVALID_ACTOR_ID;
    m_cameraID = HEIN::INVALID_ACTOR_ID;

    D3D11_VIEWPORT viewport = gameContext.deviceResources.GetScreenViewport();
    float aspectRatio = static_cast<float>(viewport.Width) / static_cast<float>(viewport.Height);
    m_proj = SimpleMath::Matrix::CreatePerspectiveFieldOfView(DirectX::XM_PI / 4.0f, aspectRatio, GameConstants::Camera::NearClipPlane, GameConstants::Camera::FarClipPlane);
    // Register all game-level components into ComponentFactory reflection registry
    HEIN::ActorFactory::RegisterGameComponents();
    // Load the Scene Data from JSON (Prioritizes GameScene.json, falls back to AutoSave.json)
    LoadSceneData(gameContext);
    // Re-establish "Glue" Connections, AI, weapons, Start(), and camera modes
    PostSceneLoadInit(gameContext);

    if (gameContext.isEditorApplication)
    {
        OpenEditor();
        m_isPlaying = false;
        m_isGameViewFocused = false;
        gameContext.isGameViewFocused = false;
        gameContext.isEditorMode = true;
        gameContext.showColliders = true;
        gameContext.showUI = true;
#if HEIN_WITH_EDITOR
        ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
#endif
        try
    {
        DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_ABSOLUTE);
    }
    catch (...)
    {
    }
        while (ShowCursor(TRUE) < 0);
    }
    else
    {
        m_debugDisplay.reset();
        m_isPlaying = true;
        gameContext.isEditorMode = false;
        gameContext.showColliders = false;
        gameContext.showUI = true;

        // In gameplay mode, keep mouse cursor hidden and relative
#if HEIN_WITH_EDITOR
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
#endif
        ::SetCursor(nullptr);
        DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_RELATIVE);
        while (ShowCursor(FALSE) >= 0);
    }

    if (HEIN::CameraController* camera = GetActiveCameraController(gameContext))
    {
        camera->UpdateMouseMode();
    }
}
// --------------------------------------------------------------------------------------
// Lifecycle Transition: OnExit
// --------------------------------------------------------------------------------------

void GameScene::SaveScene(GameContext& /*gameContext*/)
{
    const std::string serialized = SerializeSanitizedScene();
    HEIN::SceneFileHelper::WriteTextToPaths(serialized, { HEIN::SceneFileHelper::ResolveDataWritePath(m_sceneConfig.sceneFileName) });
}

void GameScene::OnExit(GameContext& gameContext)
{
    // Unload editor resources and detach debug views before shutting down the world
    m_postProcessSystem.ClearRuntimeOverride();
    UnloadEditor(gameContext);

    m_hitboxDebugScope = HitboxDebugScope::Off;
    m_wasGameViewFocused = false;
    ::ClipCursor(nullptr);
    m_isGameViewFocused = false;
    gameContext.isGameViewFocused = false;

    m_sceneWorld.Shutdown(gameContext, 0.0f);

#if HEIN_WITH_EDITOR
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
#endif
    ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
    try
    {
        DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_ABSOLUTE);
    }
    catch (...)
    {
    }
    while (ShowCursor(TRUE) < 0);
}
// --------------------------------------------------------------------------------------
// Update - Orchestrates ECS Pipeline Phases
// --------------------------------------------------------------------------------------
void GameScene::Update(GameContext& gameContext)
{
    gameContext.actorManager = &m_actorManager;
    gameContext.activeViewerActorID = m_playerID;

    gameContext.shadowSystem = &m_shadowSystem;
    gameContext.postProcessSystem = &m_postProcessSystem;

    float deltaTime = static_cast<float>(gameContext.timer.GetElapsedSeconds());
    m_rawDeltaTime = std::clamp(deltaTime, 0.0f, 0.05f);
    m_tetherPulseTime += m_rawDeltaTime;
    m_tetherVfxEmitTimer = (std::max)(0.0f, m_tetherVfxEmitTimer - m_rawDeltaTime);
    m_postProcessSystem.Update(deltaTime);

    bool isEditorVisible = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());
    gameContext.gameViewport = isEditorVisible
        ? m_debugDisplay->GetDebugUI().GetGameViewport(gameContext)
        : gameContext.deviceResources.GetScreenViewport();
    HEIN::UIComponent::SetActiveUIViewport(gameContext.gameViewport);

    // Editor & Tooling Phase: F3 toggles between Editor UI Mode and Fullscreen Gameplay Mode
    if (gameContext.isEditorApplication)
    {
        if (HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::EditorToggle))
        {
            if (m_debugDisplay == nullptr)
            {
                OpenEditor();
            }
            else
            {
                // When F3 is pressed, DebugDisplayController toggles m_isVisible.
                // If entering fullscreen gameplay mode (editor UI was visible), ensure playing simulation is active
                if (m_debugDisplay->isVisible())
                {
                    m_isPlaying = true;
                }
            }
        }
    }

    if (HEIN::Actor* viewer = GetPlayerActor())
    {
        gameContext.activeViewerActorID = viewer->GetID();
    }
    else
    {
        gameContext.activeViewerActorID = m_playerID;
    }

    if (m_debugDisplay != nullptr)
    {
        gameContext.isEditorMode = true;
        gameContext.showUI = m_debugDisplay->GetDebugUI().IsShowUIEnabled();
        m_debugDisplay->Update(gameContext, m_actorManager);
        HandleEditorActions(gameContext);
    }
    else
    {
        gameContext.isEditorMode = false;
        gameContext.showColliders = false;
        gameContext.showUI = true;
    }
    if (!m_isPlaying)
    {
        deltaTime = 0.0f;
    }
    // Input Phase
    ProcessInputPhase(gameContext);
    if (m_isPauseMenuOpen)
    {
        UpdatePauseMenu(gameContext);
        return;
    }
    // Simulation Phase (Physics, Hierarchies, LateUpdate, Collisions, Tracking)
    ProcessSimulationPhase(gameContext, deltaTime);
    // Lifecycle Phase (Garbage Collection / Death System)
    ProcessLifecyclePhase(gameContext, deltaTime);
}
// --------------------------------------------------------------------------------------
// Render - Orchestrates Rendering Passes
// --------------------------------------------------------------------------------------
void GameScene::Render(GameContext& gameContext)
{
    ID3D11DeviceContext* context = gameContext.deviceResources.GetD3DDeviceContext();
    DirectX::SimpleMath::Matrix view = DirectX::SimpleMath::Matrix::Identity;
    HEIN::CameraController* activeCamera = GetActiveCameraController(gameContext);
    if (activeCamera != nullptr)
    {
        view = activeCamera->GetView();
    }
    bool isEditorVisible = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());

    gameContext.actorManager = &m_actorManager;
    gameContext.activeViewerActorID = m_playerID;

    gameContext.shadowSystem = &m_shadowSystem;
    gameContext.postProcessSystem = &m_postProcessSystem;

    gameContext.isEditorMode = (!m_isPlaying || isEditorVisible);

    LARGE_INTEGER freq = {};
    LARGE_INTEGER t0 = {}, t1 = {}, t2 = {}, t3 = {};
    QueryPerformanceFrequency(&freq);
    const double toMs = (freq.QuadPart > 0) ? (1000.0 / static_cast<double>(freq.QuadPart)) : 0.0;

    // Dispatch single-pass GPU compute skinning once before shadows, depth pre-pass, and main 3D draw
    QueryPerformanceCounter(&t0);
    m_actorManager.DispatchSkinningAll(gameContext);
    QueryPerformanceCounter(&t1);

    // Shadow Map Depth Generation Pass
    RenderShadowPhase(gameContext, context);
    QueryPerformanceCounter(&t2);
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
        RenderMainPassPhase(gameContext, context, view);
    }
    QueryPerformanceCounter(&t3);

    GameContext::FrameTimingStats::SmoothSample(gameContext.frameTimings.renderSkinMs, static_cast<double>(t1.QuadPart - t0.QuadPart) * toMs);
    GameContext::FrameTimingStats::SmoothSample(gameContext.frameTimings.renderShadowMs, static_cast<double>(t2.QuadPart - t1.QuadPart) * toMs);
    GameContext::FrameTimingStats::SmoothSample(gameContext.frameTimings.renderMainMs, static_cast<double>(t3.QuadPart - t2.QuadPart) * toMs);
    // Ghost possession prompt is managed directly by scene UI actor (PossessPrompt)
    // Victory and GameOver banners/buttons are managed directly by scene UI actors (VictoryBanner, GameOverBanner, BackToTitleButton, RetryButton)
// Hitbox Debugger Badge Overlay
    if (gameContext.showUI && !gameContext.isSceneViewPass && m_hitboxDebugScope != HitboxDebugScope::Off)
    {
        D3D11_VIEWPORT vp = isEditorVisible
            ? m_debugDisplay->GetDebugUI().GetGameViewport(gameContext)
            : gameContext.deviceResources.GetScreenViewport();
        if (!isEditorVisible || m_debugDisplay->GetDebugUI().GetViewportLayout() != EditorViewportLayout::SceneViewOnly)
        {
#if HEIN_WITH_EDITOR
            float uiScale = std::min(vp.Width / 1280.0f, vp.Height / 720.0f);
            ImGui::SetNextWindowPos(ImVec2(vp.TopLeftX + 24.0f, vp.TopLeftY + 24.0f), ImGuiCond_Always);

            ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs;
            if (ImGui::Begin("HitboxDebugBadge", nullptr, flags))
            {
                ImGui::SetWindowFontScale(std::max(0.5f, 1.3f * uiScale));
                if (m_hitboxDebugScope == HitboxDebugScope::ActiveAttacksOnly)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.0f, 0.95f), "[F1] Hitbox Scope: ACTIVE ATTACKS ONLY");
                }
                else if (m_hitboxDebugScope == HitboxDebugScope::AllColliders)
                {
                    ImGui::TextColored(ImVec4(0.2f, 1.0f, 0.2f, 0.95f), "[F1] Hitbox Scope: ALL COLLIDERS");
                }

                // - Display active or nearest encounter trigger status (Hybrid Mode)
                bool displayedEncounter = false;
                if (auto* player = GetPlayerActor())
                {
                    if (auto* pTrans = player->GetComponent<HEIN::TransformComponent>())
                    {
                        float minDistance = 1e9f;
                        HEIN::EncounterTriggerComponent* bestEnc = nullptr;
                        std::wstring actorName = L"";

                        for (const auto& [id, actor] : m_actorManager.GetAllActors())
                        {
                            if (!actor || !actor->IsActive()) continue;
                            if (auto* enc = actor->GetComponent<HEIN::EncounterTriggerComponent>())
                            {
                                if (auto* aTrans = actor->GetComponent<HEIN::TransformComponent>())
                                {
                                    DirectX::SimpleMath::Vector3 diff = pTrans->GetPosition() - aTrans->GetPosition();
                                    diff.y = 0.0f;
                                    float dist = diff.Length();
                                    if (dist < minDistance)
                                    {
                                        minDistance = dist;
                                        bestEnc = enc;
                                        actorName = actor->GetTag();
                                    }
                                }
                            }
                        }

                        if (bestEnc != nullptr)
                        {
                            displayedEncounter = true;
                            float triggerDist = bestEnc->GetTriggerDistance();
                            bool inRange = (minDistance <= triggerDist);
                            ImVec4 color = bestEnc->HasTriggered()
                                ? ImVec4(0.7f, 0.7f, 0.7f, 0.85f)
                                : (inRange ? ImVec4(1.0f, 0.35f, 0.35f, 0.95f) : ImVec4(0.25f, 0.9f, 1.0f, 0.95f));

                            std::string nameStr = HEIN::StringUtils::ToString(actorName);
                            ImGui::TextColored(color, "Encounter [%s]: Range %.1fm | LockOn %.1fm | Dist: %.1fm [%s]", nameStr.c_str(), triggerDist, bestEnc->GetLockOnDistance(), minDistance, bestEnc->HasTriggered() ? "TRIGGERED" : (inRange ? "IN RANGE" : "OUT OF RANGE"));
                        }
                    }
                }

                if (!displayedEncounter)
                {
                    if (auto* flowComp = GetGameFlowComponent())
                    {
                        if (flowComp->IsIntroCinematicEnabled())
                        {
                            float triggerDist = flowComp->GetBossIntroTriggerDistance();
                            float currentDist = -1.0f;
                            if (auto* player = GetPlayerActor())
                            {
                                if (auto* enemy = GetEnemyActor())
                                {
                                    auto* pTrans = player->GetComponent<HEIN::TransformComponent>();
                                    auto* eTrans = enemy->GetComponent<HEIN::TransformComponent>();
                                    if (pTrans && eTrans)
                                    {
                                        DirectX::SimpleMath::Vector3 diff = pTrans->GetPosition() - eTrans->GetPosition();
                                        diff.y = 0.0f;
                                        currentDist = diff.Length();
                                    }
                                }
                            }

                            if (currentDist >= 0.0f)
                            {
                                if (!m_hasPlayedIntro)
                                {
                                    bool inRange = (currentDist <= triggerDist);
                                    ImVec4 color = inRange ? ImVec4(1.0f, 0.35f, 0.35f, 0.95f) : ImVec4(0.25f, 0.9f, 1.0f, 0.95f);
                                    ImGui::TextColored(color, "Intro Encounter Range: %.1fm | Current Dist: %.1fm [%s]",
                                        triggerDist, currentDist, inRange ? "IN RANGE" : "OUT OF RANGE");
                                }
                                else
                                {
                                    ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 0.85f), "Intro Encounter Range: %.1fm | Current Dist: %.1fm [COMPLETED]",
                                        triggerDist, currentDist);
                                }
                            }
                        }
                    }
                }

                ImGui::End();
            }
#endif
        }
    }
}
// --------------------------------------------------------------------------------------
// ECS Pipeline Phase Implementations
// --------------------------------------------------------------------------------------
void GameScene::ProcessInputPhase(GameContext& gameContext)
{
    // Hitbox Debugger toggle (F1) and debug cheat keys are editor/debug tooling only
    if (gameContext.isEditorApplication)
    {
        if (HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::HitboxDebugToggle))
        {
            int nextMode = (static_cast<int>(m_hitboxDebugScope) + 1) % 3;
            m_hitboxDebugScope = static_cast<HitboxDebugScope>(nextMode);
        }

#ifdef _DEBUG
        // Debug Cheat Key: F10 to immediately defeat enemy and trigger victory flow for testing
        if (ImGui::IsKeyPressed(ImGuiKey_F10))
        {
            if (HEIN::Actor* enemy = GetEnemyActor())
            {
                if (auto* health = enemy->GetComponent<HEIN::HealthComponent>())
                {
                    health->SetCurrentHealth(0.0f);
                }
            }
        }
#endif
    }

    bool isSceneViewOnly = (m_debugDisplay != nullptr && m_debugDisplay->isVisible() && m_debugDisplay->GetViewportLayout() == EditorViewportLayout::SceneViewOnly);

    // Escape Key Handling:
    // In Editor Mode: If Game View is currently focused, Escape releases focus back to the editor UI.
    // Escape toggles the Elden-style Pause Menu UI (Resume / Back To Title) during active gameplay.
    if (gameContext.isEditorApplication)
    {
        bool isEditorUIVisibleNow = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());
        if (m_isGameViewFocused && isEditorUIVisibleNow)
        {
#if HEIN_WITH_EDITOR
            bool isEscape = HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Escape) || ImGui::IsKeyPressed(ImGuiKey_Escape);
#else
            bool isEscape = HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Escape);
#endif
            if (isEscape)
            {
                m_isGameViewFocused = false;
            }
        }
        else if (m_flowState == GameFlowState::Gameplay && !IsMatchEnded())
        {
            if (HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Escape))
            {
                SetPauseMenuOpen(!m_isPauseMenuOpen, gameContext);
            }
        }
    }
    else if (m_flowState == GameFlowState::Gameplay && !IsMatchEnded())
    {
        if (HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Escape))
        {
            SetPauseMenuOpen(!m_isPauseMenuOpen, gameContext);
        }
    }

    if (m_isPauseMenuOpen)
    {
        UpdateViewportCursorAndFocus(gameContext);
        return;
    }

    HEIN::CameraController* camera = GetActiveCameraController(gameContext);
    HEIN::Actor* player = GetPlayerActor();

    UpdateViewportCursorAndFocus(gameContext);

    // Camera Input Processing
    if (!isSceneViewOnly && camera != nullptr)
    {
#if HEIN_WITH_EDITOR
        bool isEditorUIVisible = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());
        if (gameContext.isEditorApplication && isEditorUIVisible)
        {
            // Windowed Editor Mode: Game View controls behave like Scene View inspection
            HEIN::CameraInputState cameraInput;
            const ImVec2& gamePos = m_debugDisplay->GetDebugUI().GetGameContentPos();
            const ImVec2& gameSize = m_debugDisplay->GetDebugUI().GetGameContentSize();
            ImGuiIO& io = ImGui::GetIO();

            bool isMouseInGame = (gameSize.x > 10.0f && gameSize.y > 10.0f &&
                                  io.MousePos.x >= gamePos.x && io.MousePos.x <= gamePos.x + gameSize.x &&
                                  io.MousePos.y >= gamePos.y && io.MousePos.y <= gamePos.y + gameSize.y);
            bool isGameHovered = isMouseInGame || m_debugDisplay->GetDebugUI().IsGameViewHovered();
            bool isRightDown = gameContext.mouseState.rightButton || io.MouseDown[ImGuiMouseButton_Right];
            bool isMiddleDown = gameContext.mouseState.middleButton || io.MouseDown[ImGuiMouseButton_Middle];
            bool isGizmoActive = ImGuizmo::IsOver() || ImGuizmo::IsUsing();

            if ((isGameHovered || isRightDown || isMiddleDown) && !isGizmoActive)
            {
                cameraInput.mouseX = io.MouseDelta.x;
                cameraInput.mouseY = io.MouseDelta.y;
                cameraInput.isRightMouseDown = isRightDown;
                cameraInput.isMiddleMouseDown = isMiddleDown;
                cameraInput.scrollWheelDelta = io.MouseWheel * 120.0f;
                cameraInput.ignoreScroll = (io.MouseWheel == 0.0f);
                cameraInput.ignoreMovement = false;
                camera->ProcessInput(cameraInput);
            }
        }
        else
#endif
        if (m_flowState == GameFlowState::Intro || IsMatchEnded() || !m_isGameViewFocused || m_focusJustAcquired)
        {
            HEIN::CameraInputState cameraInput;
            cameraInput.mouseX = 0.0f;
            cameraInput.mouseY = 0.0f;
            cameraInput.isLeftMouseDown = false;
            cameraInput.scrollWheelDelta = 0.0f;
            cameraInput.ignoreScroll = true;
            cameraInput.ignoreMovement = true;
            camera->ProcessInput(cameraInput);
        }
        else
        {
            HEIN::CameraInputState cameraInput;
            const DirectX::Mouse::State& mouseState = gameContext.mouseState;

            if (mouseState.positionMode == DirectX::Mouse::MODE_RELATIVE)
            {
                cameraInput.mouseX = static_cast<float>(mouseState.x);
                cameraInput.mouseY = static_cast<float>(mouseState.y);
            }
            else
            {
                auto mouseDelta = gameContext.inputManager->GetMouseDelta();
                cameraInput.mouseX = static_cast<float>(mouseDelta.first);
                cameraInput.mouseY = static_cast<float>(mouseDelta.second);
            }

            cameraInput.isLeftMouseDown = mouseState.leftButton;
            cameraInput.scrollWheelDelta = 0.0f;
            cameraInput.ignoreScroll = true;
            cameraInput.ignoreMovement = false;

            camera->ProcessInput(cameraInput);

            HEIN::CameraType targetCameraType;
            bool cameraSwitchRequested = gameContext.inputManager->WasCameraSwitchPressed(gameContext, targetCameraType);

            // Support Tab key or Middle Mouse click for LockOn toggle
            if (!cameraSwitchRequested && (gameContext.keyboardTracker.pressed.Tab ||
                gameContext.mouseButtonTracker.middleButton == DirectX::Mouse::ButtonStateTracker::PRESSED))
            {
                if (!m_possessionSystem.IsGhost() && (!player || !IsActorGhostMode(player)))
                {
                    targetCameraType = HEIN::CameraType::LockOn;
                    cameraSwitchRequested = true;
                }
            }

            if (cameraSwitchRequested && !m_possessionSystem.IsSlingshotActive())
            {
                if (targetCameraType == HEIN::CameraType::Spring)
                {
                    camera->RequestSwitch(targetCameraType);
                }
                else if (targetCameraType == HEIN::CameraType::LockOn)
                {
                    if (camera->GetCurrentCameraType() == HEIN::CameraType::LockOn)
                    {
                        camera->RequestSwitch(HEIN::CameraType::Spring);
                        camera->ApplyRequest();
                    }
                    else if (!m_possessionSystem.IsGhost() && (!player || !IsActorGhostMode(player)))
                    {
                        DirectX::SimpleMath::Vector3 camPos = camera->GetPosition();
                        DirectX::SimpleMath::Vector3 camForward = DirectX::SimpleMath::Vector3::Transform(
                            DirectX::SimpleMath::Vector3::Forward,
                            camera->GetRotation()
                        );
                        const float lockRange = std::max(260.0f, camera->GetLockOnCameraConfig().maxLockRange);
                        HEIN::ActorID bestTarget = HEIN::LockOnCameraMode::FindBestLockOnTarget(
                            &m_actorManager,
                            player ? player->GetID() : HEIN::INVALID_ACTOR_ID,
                            camPos,
                            camForward,
                            lockRange
                        );
                        // Fallback to the nearest valid hostile within lock range if the Boss is slightly outside the forward cone.
                        if (bestTarget == HEIN::INVALID_ACTOR_ID && player != nullptr)
                        {
                            const auto* playerTrans = player->GetComponent<HEIN::TransformComponent>();
                            const auto* playerFaction = player->GetComponent<HEIN::FactionComponent>();
                            if (playerTrans != nullptr)
                            {
                                float nearestDistSq = lockRange * lockRange;
                                for (HEIN::FactionComponent* candFaction : m_actorManager.GetActiveComponents<HEIN::FactionComponent>())
                                {
                                    if (!candFaction || !candFaction->IsTargetable()) continue;
                                    HEIN::Actor* cand = candFaction->GetOwner();
                                    if (!cand || cand == player || !cand->IsActive()) continue;
                                    if (playerFaction != nullptr && !playerFaction->IsHostileTo(candFaction)) continue;
                                    if (const auto* health = cand->GetComponent<HEIN::HealthComponent>())
                                    {
                                        if (health->isDead()) continue;
                                    }
                                    if (const auto* candTrans = cand->GetComponent<HEIN::TransformComponent>())
                                    {
                                        const float dSq = DirectX::SimpleMath::Vector3::DistanceSquared(playerTrans->GetPosition(), candTrans->GetPosition());
                                        if (dSq < nearestDistSq)
                                        {
                                            nearestDistSq = dSq;
                                            bestTarget = cand->GetID();
                                        }
                                    }
                                }
                            }
                        }
                        if (bestTarget != HEIN::INVALID_ACTOR_ID)
                        {
                            camera->RequestSwitch(HEIN::CameraType::LockOn);
                            camera->ApplyRequest();
                            if (auto* lockOn = dynamic_cast<HEIN::LockOnCameraMode*>(camera->GetCurrentCameraMode()))
                            {
                                lockOn->SetTargetID(bestTarget);
                            }
                        }
                        else
                        {
                            if (camera->GetCurrentCameraType() != HEIN::CameraType::Spring)
                            {
                                camera->RequestSwitch(HEIN::CameraType::Spring);
                                camera->ApplyRequest();
                            }
                            if (auto* springCam = dynamic_cast<HEIN::SpringCameraMode*>(camera->GetCurrentCameraMode()))
                            {
                                springCam->RecenterBehindActor();
                            }
                        }
                    }
                }
                else
                {
                    camera->RequestSwitch(targetCameraType);
                }
            }
        }
    }

    // Player Input Processing: Requires active Play Mode, valid player actor, and focused Game View
    bool canControlPlayer = m_isPlaying && player != nullptr && !m_possessionSystem.IsDying() &&
                            !m_possessionSystem.IsSlingshotActive() &&
                            m_flowState == GameFlowState::Gameplay && !IsMatchEnded() &&
                            !isSceneViewOnly && m_isGameViewFocused;

    if (canControlPlayer)
    {
        if (auto* inputComp = player->GetComponent<HEIN::PlayerInputComponent>())
        {
            inputComp->BroadcastInputActions(gameContext);
            inputComp->ProcessInput(gameContext);
        }
    }
    else if (m_isPlaying && player != nullptr && gameContext.isEditorApplication && !m_isGameViewFocused)
    {
        // When Game View is not focused in editor play mode, hold player stationary
        if (auto* messenger = HEIN::Messenger::GetInstance())
        {
            messenger->Notify(player->GetID(), HEIN::GameplayMessage::COMBAT_STOP_MOVEMENT);
            messenger->Notify(player->GetID(), HEIN::GameplayMessage::COMBAT_STOP_BLOCK);
        }
        if (auto* inputComp = player->GetComponent<HEIN::PlayerInputComponent>())
        {
            inputComp->ProcessInput(gameContext);
        }
    }
    else if (player != nullptr && m_flowState == GameFlowState::Intro)
    {
        // - Firmly hold player stationary in Idle pose during intro cutscene
        if (auto* bb = player->GetComponent<HEIN::CombatBlackBoard>())
        {
            bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
        }
        if (auto* rb = player->GetComponent<HEIN::RigidBodyComponent>())
        {
            rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        }
        if (auto* cm = player->GetComponent<HEIN::CharacterMovementComponent>())
        {
            cm->ClearImpulse();
        }
        if (auto* animator = player->GetComponent<HEIN::AnimatorComponent>())
        {
            if (animator->HasAnimation("Idle"))
            {
                animator->CrossfadeAnimation("Idle", 0.12f, false);
            }
        }
    }

    const float rawDt = m_isPlaying ? m_rawDeltaTime : 0.0f;
    const float worldDt = rawDt * m_possessionSystem.GetWorldTimeScale();
    UpdateGhostPossessionSystem(gameContext, rawDt, worldDt);
    QueueSoulTetherVisuals(gameContext);
}

void GameScene::UpdateViewportCursorAndFocus(GameContext& gameContext)
{
    // Editor vs. Fullscreen Gameplay Focus Management:
    // When editor UI (inspector, hierarchy, docks) is visible:
    // Never change or capture the mouse on click; keep mouse visible desktop arrow in absolute mode.
    // When editor UI is closed via F3 (only gameplay):
    // Hide cursor and capture mouse in relative mode for full player and camera control.
    if (gameContext.isEditorApplication)
    {
        bool isEditorUIVisible = (m_debugDisplay != nullptr && m_debugDisplay->isVisible());
        if (isEditorUIVisible)
        {
            m_isGameViewFocused = false;
        }
        else
        {
            m_isPlaying = true;
            m_isGameViewFocused = ((m_flowState == GameFlowState::Gameplay || m_flowState == GameFlowState::Intro) && !IsMatchEnded());
        }
    }
    else
    {
        m_isGameViewFocused = ((m_flowState == GameFlowState::Gameplay || m_flowState == GameFlowState::Intro) && !IsMatchEnded() && !m_isPauseMenuOpen);
    }

    gameContext.isGameViewFocused = m_isGameViewFocused;

    // Intro Cutscene Input: allow player to skip intro cutscene with Space, Enter, or Escape (keep Q free for Soul Sling).
    if (m_flowState == GameFlowState::Intro)
    {
#if HEIN_WITH_EDITOR
        bool skipIntro = ImGui::IsKeyPressed(ImGuiKey_Space) || ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
            HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Jump);
#else
        bool skipIntro = HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Jump) ||
            HEIN::InputManager::WasActionPressed(gameContext, HEIN::InputAction::Escape);
#endif
        if (skipIntro)
        {
            if (auto* enc = GetActiveEncounterComponent())
            {
                enc->SkipCutscene(gameContext);
            }
            ChangeFlowState(GameFlowState::Gameplay, gameContext);
        }
    }

    m_focusJustAcquired = (m_isGameViewFocused && !m_wasGameViewFocused);
    m_wasGameViewFocused = m_isGameViewFocused;

    if (m_focusJustAcquired && gameContext.inputManager != nullptr)
    {
        gameContext.inputManager->ResetMouseDelta();
    }

    // Cursor Visibility, Confinement & Mouse Mode Management:
    // When Game View is focused: Cursor is hidden and mouse operates in relative mode (raw deltas).
    // When Game View is NOT focused (or in menus/editor): Cursor is visible and mouse operates in absolute mode.
    if (!m_isGameViewFocused)
    {
        ::ClipCursor(nullptr);
#if HEIN_WITH_EDITOR
        ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
        const bool skipRedundantEditorSetMode = gameContext.isEditorApplication &&
            (DirectX::Mouse::Get().GetState().positionMode == DirectX::Mouse::MODE_ABSOLUTE);
#else
        constexpr bool skipRedundantEditorSetMode = false;
#endif
        ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
        if (!skipRedundantEditorSetMode)
        {
            try
            {
                DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_ABSOLUTE);
            }
            catch (...)
            {
            }
        }
        while (ShowCursor(TRUE) < 0);
    }
    else
    {
#if HEIN_WITH_EDITOR
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
#endif
        ::SetCursor(nullptr);
        DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_RELATIVE);
        while (ShowCursor(FALSE) >= 0);

        HWND hWnd = gameContext.deviceResources.GetWindow();
        if (hWnd != nullptr && ::GetForegroundWindow() == hWnd)
        {
            const D3D11_VIEWPORT& gameVp = gameContext.gameViewport;
            if (gameVp.Width > 10.0f && gameVp.Height > 10.0f)
            {
                POINT ptTopLeft = { static_cast<LONG>(gameVp.TopLeftX), static_cast<LONG>(gameVp.TopLeftY) };
                POINT ptBottomRight = { static_cast<LONG>(gameVp.TopLeftX + gameVp.Width), static_cast<LONG>(gameVp.TopLeftY + gameVp.Height) };
                ::ClientToScreen(hWnd, &ptTopLeft);
                ::ClientToScreen(hWnd, &ptBottomRight);
                RECT clipRect = { ptTopLeft.x, ptTopLeft.y, ptBottomRight.x, ptBottomRight.y };
                ::ClipCursor(&clipRect);
            }
            else
            {
                ::ClipCursor(nullptr);
            }
        }
    }
}

void GameScene::UpdateGhostPossessionSystem(GameContext& gameContext, float rawDt, float worldDt)
{
    HEIN::Actor* player = GetPlayerActor();
    HEIN::ActorID lockedTargetID = HEIN::INVALID_ACTOR_ID;
    if (HEIN::CameraController* camera = GetActiveCameraController(gameContext))
    {
        if (auto* lockOn = dynamic_cast<HEIN::LockOnCameraMode*>(camera->GetCurrentCameraMode()))
        {
            lockedTargetID = lockOn->GetTargetID();
        }
    }
    if (lockedTargetID == HEIN::INVALID_ACTOR_ID && player != nullptr)
    {
        if (const auto* playerFaction = player->GetComponent<HEIN::FactionComponent>())
        {
            if (playerFaction->IsLockedOn() && playerFaction->GetTargetID() != HEIN::INVALID_ACTOR_ID)
            {
                lockedTargetID = playerFaction->GetTargetID();
            }
        }
    }

    const HEIN::SlingshotVisualState prevSlingshotVis = m_possessionSystem.GetVisualState();
    const bool prevHadRegTarget = m_possessionSystem.HasRegisteredTargetVessel(m_actorManager, player);
    bool slingCompletedThisFrame = false;
    bool possessedOrAttunedThisFrame = false;
    float slingFlightDist = 0.0f;

    HEIN::PossessionCallbacks callbacks;
    callbacks.onSlingshotPhaseChanged = [&](HEIN::SlingshotPhase newPhase)
    {
        HEIN::CameraController* camera = GetActiveCameraController(gameContext);
        if (!camera) return;

        if (newPhase == HEIN::SlingshotPhase::Aiming || newPhase == HEIN::SlingshotPhase::InFlight || newPhase == HEIN::SlingshotPhase::Intercepted)
        {
            if (camera->GetCurrentCameraType() != HEIN::CameraType::Transit)
            {
                camera->SetBlendDuration(0.14f);
                camera->RequestPush(HEIN::CameraType::Transit);
                camera->ApplyRequest();
            }
            SyncTransitCamera(gameContext);
        }
        else if (newPhase == HEIN::SlingshotPhase::None)
        {
            if (camera->GetCurrentCameraType() == HEIN::CameraType::Transit)
            {
                camera->SetBlendDuration(0.18f);
                camera->RequestPop(HEIN::CameraType::Transit);
                camera->ApplyRequest();
            }
        }
    };

    callbacks.onVesselPossessed = [&](HEIN::Actor* possessedVessel, bool preserveLockOn, HEIN::ActorID savedLockTargetID, bool /*wasNearMiss*/)
    {
        if (!possessedVessel) return;
        possessedOrAttunedThisFrame = true;
        if (prevSlingshotVis.phase == HEIN::SlingshotPhase::InFlight)
        {
            slingCompletedThisFrame = true;
            slingFlightDist = DirectX::SimpleMath::Vector3::Distance(prevSlingshotVis.startPos, prevSlingshotVis.endPos);
        }
        m_playerID = possessedVessel->GetID();
        gameContext.activeViewerActorID = m_playerID;

        if (HEIN::CameraController* camera = GetActiveCameraController(gameContext))
        {
            // Capture the bullet-cam pose so landing smoothly whip-blends into Lock-On instead of hard-cutting.
            const HEIN::CameraData prevCamSnap = camera->GetCameraData();
            SetupCameraModes(gameContext, camera, possessedVessel->GetComponent<HEIN::SkinnedModelComponent>());

            HEIN::ActorID desiredLockID = savedLockTargetID;
            if (desiredLockID == HEIN::INVALID_ACTOR_ID && preserveLockOn)
            {
                if (HEIN::Actor* enemy = GetEnemyActor())
                {
                    desiredLockID = enemy->GetID();
                }
            }
            if (desiredLockID != HEIN::INVALID_ACTOR_ID && m_actorManager.GetActor(desiredLockID) != nullptr)
            {
                camera->RequestSwitch(HEIN::CameraType::LockOn);
                camera->ApplyRequest();
                if (auto* lockOn = dynamic_cast<HEIN::LockOnCameraMode*>(camera->GetCurrentCameraMode()))
                {
                    lockOn->SetTargetID(desiredLockID);
                    lockOn->SnapOrbitBehindOwner();
                }
            }
            else
            {
                camera->RequestSwitch(HEIN::CameraType::Spring);
                camera->ApplyRequest();
            }
            camera->StartBlendFromSnapshot(prevCamSnap, 0.22f);
            camera->UpdateMouseMode();
        }
    };

    callbacks.onSoulGameOver = [&]()
    {
        if (auto* flowComp = GetGameFlowComponent(); flowComp && flowComp->IsRespawnOnDeathEnabled())
        {
            RespawnPlayerInScene(gameContext);
            return;
        }
        if (m_flowState != GameFlowState::GameOver)
        {
            ChangeFlowState(GameFlowState::GameOver, gameContext);
        }
    };

    m_possessionSystem.UpdatePossessionInput(
        gameContext,
        m_actorManager,
        player,
        m_isPlaying && m_flowState == GameFlowState::Gameplay && !IsMatchEnded(),
        rawDt,
        worldDt,
        lockedTargetID,
        callbacks
    );

    // Sync live Soul Sling HUD indicator state (ready, cooldown, aiming tension, line threat, zero-stamina alert).
    HEIN::Actor* activePlayer = GetPlayerActor();
    const auto* activeBB = activePlayer ? activePlayer->GetComponent<HEIN::CombatBlackBoard>() : nullptr;
    const bool isStaminaLocked = (activeBB != nullptr && activeBB->IsMovementStaminaLocked());
    const bool hasRegTarget = m_possessionSystem.HasRegisteredTargetVessel(m_actorManager, activePlayer);
    const HEIN::SlingshotVisualState& vis = m_possessionSystem.GetVisualState();
    // Drive dynamic Hold-Q slow-mo / flight / danger-vignette overlay; live Ghost roam is handled directly by the actor's PostProcessVolumeComponent.
    const bool inGameplay = m_isPlaying && m_flowState == GameFlowState::Gameplay && !IsMatchEnded();
    const float slowMoFactor = std::clamp((1.0f - m_possessionSystem.GetWorldTimeScale()) / 0.75f, 0.0f, 1.0f);
    const bool isLiveGhost = m_possessionSystem.IsGhost() || (activePlayer != nullptr && IsActorGhostMode(activePlayer));
    const auto* activeViewerVolume = activePlayer ? activePlayer->GetComponent<HEIN::PostProcessVolumeComponent>() : nullptr;
    const bool activeViewerDrivesOwnVolume = (activeViewerVolume != nullptr && activeViewerVolume->GetActivationScope() == HEIN::PostProcessActivationScope::ActiveViewerOnly);
    const bool showDangerVignette = vis.isLineThreatened || vis.phase == HEIN::SlingshotPhase::Intercepted;
    const bool showFlightBlur = (vis.phase == HEIN::SlingshotPhase::InFlight || vis.phase == HEIN::SlingshotPhase::Intercepted);
    const float fallbackGhostWeight = (isLiveGhost && !activeViewerDrivesOwnVolume) ? 0.48f : 0.0f;
    const float realmTargetWeight = inGameplay ? std::max(slowMoFactor, fallbackGhostWeight) : 0.0f;

    if (realmTargetWeight > 0.001f || (inGameplay && (showDangerVignette || showFlightBlur)))
    {
        // Reuse the authored viewer-scoped PostProcessVolumeComponent look from the scene so zero look values are hardcoded here.
        HEIN::PostProcessSettings soulRealm;
        bool foundAuthoredLook = false;
        if (activeViewerVolume != nullptr)
        {
            soulRealm = activeViewerVolume->GetSettings();
            foundAuthoredLook = true;
        }
        else
        {
            for (const auto& [actorId, actorPtr] : m_actorManager.GetAllActors())
            {
                if (!actorPtr) continue;
                if (const auto* vol = actorPtr->GetComponent<HEIN::PostProcessVolumeComponent>())
                {
                    if (vol->GetActivationScope() == HEIN::PostProcessActivationScope::ActiveViewerOnly)
                    {
                        soulRealm = vol->GetSettings();
                        foundAuthoredLook = true;
                        break;
                    }
                }
            }
        }
        if (!foundAuthoredLook)
        {
            soulRealm.ApplyPreset(HEIN::PostProcessPreset::SoulRealm);
        }

        soulRealm.enableVignette = true;
        soulRealm.vignetteSmoothness = 0.62f;
        if (showDangerVignette)
        {
            soulRealm.vignetteIntensity = 0.56f;
            soulRealm.vignetteColor = DirectX::SimpleMath::Vector3(0.46f, 0.03f, 0.06f);
        }
        soulRealm.enableRadialBlur = showFlightBlur;
        soulRealm.radialBlurStrength = showFlightBlur ? 0.045f : 0.0f;
        const float effectiveWeight = std::max(realmTargetWeight, showDangerVignette ? 0.55f : 0.0f);
        m_postProcessSystem.SetRuntimeOverride(effectiveWeight, soulRealm);
    }
    else
    {
        m_postProcessSystem.ClearRuntimeOverride();
    }

    // Publish Soul Sling runtime state into PossessionSystem so any UIComponent IconSlot bound to "Ability.SoulSling" pulls it automatically.
    const float cdRem = m_possessionSystem.GetSwapCooldownRemaining();
    const float cdMax = m_possessionSystem.GetBaseSwapCooldown();
    const bool isActiveSling = (vis.phase == HEIN::SlingshotPhase::Aiming || vis.phase == HEIN::SlingshotPhase::InFlight);
    const bool isReady = hasRegTarget && (cdRem <= 0.01f) && (vis.phase == HEIN::SlingshotPhase::None);
    const bool isDanger = (isActiveSling && vis.isLineThreatened) || vis.phase == HEIN::SlingshotPhase::Intercepted;
    const float aimRemBar = (vis.phase == HEIN::SlingshotPhase::Aiming) ? (1.0f - vis.aimTensionRatio) : 0.0f;
    const std::string statusTag = (isReady && isStaminaLocked) ? "SLING" : "";

    HEIN::UISlotBindingState slingHudState;
    slingHudState.hasEntry = true;
    slingHudState.isReady = isReady;
    slingHudState.isActive = isActiveSling;
    slingHudState.isAlerting = isStaminaLocked;
    slingHudState.isDanger = isDanger;
    slingHudState.cooldownRemaining = cdRem;
    slingHudState.cooldownMax = cdMax;
    slingHudState.progressBarRatio = aimRemBar;
    slingHudState.statusLabel = statusTag;
    HEIN::PossessionSystem::PublishAbilityHudState(slingHudState);

    for (HEIN::UIComponent* uiComp : m_actorManager.GetActiveComponents<HEIN::UIComponent>())
    {
        if (uiComp) uiComp->SetPulseTime(m_tetherPulseTime);
    }

    // Feed generic runtime observations into any ContextualHintComponent for non-blocking Soul-Whisper prompts.
    const auto hintComponents = m_actorManager.GetActiveComponents<HEIN::ContextualHintComponent>();
    if (!hintComponents.empty())
    {
        HEIN::HintObservationContext hintCtx;
        hintCtx.isGameplayActive = inGameplay;
        hintCtx.isGhost = isLiveGhost;
        hintCtx.hasRegisteredTargetVessel = hasRegTarget;
        hintCtx.isStaminaLocked = isStaminaLocked;
        hintCtx.isSlingshotActive = isActiveSling;
        hintCtx.justCompletedSling = slingCompletedThisFrame;
        hintCtx.justPossessedOrAttuned = possessedOrAttunedThisFrame || (!prevHadRegTarget && hasRegTarget);
        hintCtx.lastSlingDistance = slingFlightDist;
        hintCtx.observedActorID = activePlayer ? activePlayer->GetID() : HEIN::INVALID_ACTOR_ID;

        // Compute world torso center for any nearby possessable vessel so the clean Unreal-style center dot renders over it.
        const HEIN::ActorID nearbyVesselID = m_possessionSystem.GetTargetVesselID();
        if (vis.phase == HEIN::SlingshotPhase::None && !m_possessionSystem.IsDying() && nearbyVesselID != HEIN::INVALID_ACTOR_ID)
        {
            if (HEIN::Actor* nearbyVessel = m_actorManager.GetActor(nearbyVesselID))
            {
                if (const auto* vt = nearbyVessel->GetComponent<HEIN::TransformComponent>())
                {
                    DirectX::SimpleMath::Vector3 centerOffset(0.0f, 9.5f, 0.0f);
                    if (const auto* vf = nearbyVessel->GetComponent<HEIN::FactionComponent>())
                    {
                        const DirectX::SimpleMath::Vector3 lockOff = vf->GetLockOnOffset();
                        if (lockOff.LengthSquared() > 0.01f) centerOffset = lockOff;
                    }
                    hintCtx.hasNearbyPossessTarget = true;
                    hintCtx.nearbyPossessWorldPos = vt->GetPosition() + centerOffset;
                    if (const auto* vp = nearbyVessel->GetComponent<HEIN::PossessableComponent>())
                    {
                        hintCtx.nearbyPossessIsRegistered = vp->IsRegistered() || vp->IsOccupied();
                    }
                }
            }
        }

        if (activePlayer)
        {
            if (const auto* activeFaction = activePlayer->GetComponent<HEIN::FactionComponent>())
            {
                hintCtx.isLockedOn = activeFaction->IsLockedOn();
                const HEIN::ActorID lockedEnemyID = activeFaction->GetTargetID();
                if (hintCtx.isLockedOn && lockedEnemyID != HEIN::INVALID_ACTOR_ID)
                {
                    if (HEIN::Actor* lockedEnemy = m_actorManager.GetActor(lockedEnemyID))
                    {
                        const auto* eh = lockedEnemy->GetComponent<HEIN::HealthComponent>();
                        if (!eh || !eh->isDead())
                        {
                            if (const auto* et = lockedEnemy->GetComponent<HEIN::TransformComponent>())
                            {
                                DirectX::SimpleMath::Vector3 lockOff(0.0f, 10.0f, 0.0f);
                                if (const auto* ef = lockedEnemy->GetComponent<HEIN::FactionComponent>())
                                {
                                    const DirectX::SimpleMath::Vector3 fOff = ef->GetLockOnOffset();
                                    if (fOff.LengthSquared() > 0.01f) lockOff = fOff;
                                }
                                hintCtx.hasLockedTarget = true;
                                hintCtx.lockedTargetWorldPos = et->GetPosition() + lockOff;
                            }
                        }
                    }
                }
            }
            if (const auto* activeLoadout = activePlayer->GetComponent<HEIN::EquipmentLoadoutComponent>())
            {
                const HEIN::LoadoutChannel* spellCh = activeLoadout->FindChannel("Spells");
                hintCtx.hasSpellChannel = (spellCh != nullptr && !spellCh->entries.empty());
            }
            if (const auto* activeHealth = activePlayer->GetComponent<HEIN::HealthComponent>())
            {
                hintCtx.activeHealthRatio = (activeHealth->GetMaxHealth() > 0.0f)
                    ? (activeHealth->GetCurrentHealth() / activeHealth->GetMaxHealth())
                    : 1.0f;
            }
            if (const auto* playerTransform = activePlayer->GetComponent<HEIN::TransformComponent>())
            {
                // Detect active combat generically by checking if any awake hostile actor is within engagement range.
                const DirectX::SimpleMath::Vector3 pPos = playerTransform->GetPosition();
                constexpr float kCombatRangeSq = 60.0f * 60.0f;
                for (const auto& pair : m_actorManager.GetAllActors())
                {
                    HEIN::Actor* cand = pair.second.get();
                    if (!cand || cand == activePlayer || !cand->IsActive()) continue;
                    const auto* f = cand->GetComponent<HEIN::FactionComponent>();
                    if (!f || (f->GetFactionMask() & 2u) == 0u) continue;
                    const auto* h = cand->GetComponent<HEIN::HealthComponent>();
                    if (h && h->isDead()) continue;
                    const auto* enc = cand->GetComponent<HEIN::EncounterTriggerComponent>();
                    if (enc && enc->IsEncounterDormant()) continue;
                    if (const auto* t = cand->GetComponent<HEIN::TransformComponent>())
                    {
                        if (DirectX::SimpleMath::Vector3::DistanceSquared(pPos, t->GetPosition()) <= kCombatRangeSq)
                        {
                            hintCtx.isInCombat = true;
                            break;
                        }
                    }
                }
            }
        }

        for (HEIN::ContextualHintComponent* hintComp : hintComponents)
        {
            if (hintComp) hintComp->UpdateObservation(hintCtx);
        }
    }
}

void GameScene::SyncTransitCamera(GameContext& gameContext)
{
    HEIN::CameraController* camera = GetActiveCameraController(gameContext);
    if (!camera) return;
    auto* transitCam = dynamic_cast<HEIN::TransitCameraMode*>(camera->GetCurrentCameraMode());
    if (!transitCam) return;

    const HEIN::SlingshotVisualState& vis = m_possessionSystem.GetVisualState();
    if (vis.phase == HEIN::SlingshotPhase::Aiming)
    {
        transitCam->SetPhase(HEIN::TransitCameraPhase::Aim);
    }
    else if (vis.phase == HEIN::SlingshotPhase::InFlight)
    {
        transitCam->SetPhase(HEIN::TransitCameraPhase::Flight);
    }
    else if (vis.phase == HEIN::SlingshotPhase::Intercepted)
    {
        transitCam->SetPhase(HEIN::TransitCameraPhase::Intercept);
    }
    transitCam->SetFramingAnchors(vis.startPos, vis.endPos, vis.soulPos, vis.flightDir, vis.soulActorID);
    transitCam->SetThreatFocus(vis.hasThreat, vis.threatPos);
    transitCam->SetAimTensionRatio(vis.aimTensionRatio);
    transitCam->SetInterceptPoint(vis.interceptPos);
}

void GameScene::QueueSoulTetherVisuals(GameContext& /*gameContext*/)
{
    auto clearLastRibbon = [&]()
    {
        if (m_lastTetherVfxActorID != HEIN::INVALID_ACTOR_ID)
        {
            if (HEIN::Actor* prev = m_actorManager.GetActor(m_lastTetherVfxActorID))
            {
                if (auto* prevParticle = prev->GetComponent<HEIN::ParticleComponent>())
                {
                    prevParticle->ClearArcRibbon();
                }
            }
            m_lastTetherVfxActorID = HEIN::INVALID_ACTOR_ID;
        }
    };

    const HEIN::SlingshotVisualState& vis = m_possessionSystem.GetVisualState();
    if (vis.phase != HEIN::SlingshotPhase::Aiming && vis.phase != HEIN::SlingshotPhase::InFlight)
    {
        clearLastRibbon();
        return;
    }

    // Only attach the ribbon to an active, visible actor so hidden standby Ghosts never swallow the draw call.
    HEIN::Actor* vfxOwner = m_actorManager.GetActor(vis.soulActorID);
    if (!vfxOwner || !vfxOwner->IsActive() || !vfxOwner->IsVisible())
    {
        vfxOwner = GetPlayerActor();
    }
    if (!vfxOwner || !vfxOwner->IsActive() || !vfxOwner->IsVisible())
    {
        clearLastRibbon();
        return;
    }
    if (m_lastTetherVfxActorID != vfxOwner->GetID())
    {
        clearLastRibbon();
        m_lastTetherVfxActorID = vfxOwner->GetID();
    }

    auto* particleComp = vfxOwner->GetComponent<HEIN::ParticleComponent>();
    if (!particleComp)
    {
        particleComp = vfxOwner->AddComponent<HEIN::ParticleComponent>(&m_actorManager);
    }
    if (!particleComp) return;

    const DirectX::SimpleMath::Vector3 arcStart = (vis.phase == HEIN::SlingshotPhase::InFlight) ? vis.soulPos : vis.startPos;
    const DirectX::SimpleMath::Vector3 arcEnd = vis.endPos;
    float configuredAimLift = 5.5f;
    if (HEIN::Actor* srcVessel = m_actorManager.GetActor(vis.sourceVesselID))
    {
        if (const auto* p = srcVessel->GetComponent<HEIN::PossessableComponent>())
        {
            configuredAimLift = p->GetTetherArcLift();
        }
    }
    const float arcLift = (vis.phase == HEIN::SlingshotPhase::Aiming) ? configuredAimLift : (configuredAimLift * 0.45f);
    const float ribbonWidth = (vis.phase == HEIN::SlingshotPhase::Aiming)
        ? (0.55f + 0.35f * vis.aimTensionRatio)
        : 0.70f;
    const float emissiveMult = 1.0f + 0.65f * vis.aimTensionRatio;

    static constexpr char kSoulSlingVFXPath[] = "Resources/Data/VFX/SoulSlingVFX.json";
    const float flash = 0.55f + 0.45f * std::sin(m_tetherPulseTime * 22.0f);
    const DirectX::SimpleMath::Vector4 dangerCore(1.0f, 0.35f * flash, 0.25f * flash, 1.0f);
    const DirectX::SimpleMath::Vector4 dangerEdge(1.0f, 0.08f, 0.08f, 0.95f);
    const DirectX::SimpleMath::Vector4* corePtr = vis.isLineThreatened ? &dangerCore : nullptr;
    const DirectX::SimpleMath::Vector4* edgePtr = vis.isLineThreatened ? &dangerEdge : nullptr;

    particleComp->QueueArcRibbon(arcStart, arcEnd, arcLift, ribbonWidth, 20, kSoulSlingVFXPath, corePtr, edgePtr, emissiveMult);

    if (m_tetherVfxEmitTimer <= 0.0f)
    {
        m_tetherVfxEmitTimer = 0.085f;
        particleComp->EmitAssetCue(kSoulSlingVFXPath, "SoulAnchor", arcStart, DirectX::SimpleMath::Vector3::UnitY, 1.0f, DirectX::SimpleMath::Vector3::Zero, edgePtr);
        particleComp->EmitAssetCue(kSoulSlingVFXPath, "SoulTarget", arcEnd, DirectX::SimpleMath::Vector3::UnitY, 1.0f, DirectX::SimpleMath::Vector3::Zero, edgePtr);
        if (vis.isLineThreatened && vis.hasThreat)
        {
            particleComp->EmitAssetCue(kSoulSlingVFXPath, "SoulThreat", vis.threatPos, DirectX::SimpleMath::Vector3::UnitY, 1.0f);
        }
    }
}

void GameScene::UpdateEncounterTriggersAndLockOn(GameContext& gameContext, float deltaTime)
{
    // Update EncounterTriggerComponent states (AI wake-up delay and unfreeze synchronization)
    for (HEIN::EncounterTriggerComponent* enc : m_actorManager.GetActiveComponents<HEIN::EncounterTriggerComponent>())
    {
        if (enc != nullptr)
        {
            enc->UpdateEncounter(deltaTime, gameContext);
        }
    }

    // Hybrid Mode: evaluate actors with EncounterTriggerComponent (supports Boss1, Boss2, etc.)
    HEIN::Actor* player = GetPlayerActor();
    HEIN::TransformComponent* pTrans = (player && !m_possessionSystem.IsGhost() && !IsActorGhostMode(player))
        ? player->GetComponent<HEIN::TransformComponent>()
        : nullptr;

    if (pTrans != nullptr)
    {
        for (HEIN::EncounterTriggerComponent* enc : m_actorManager.GetActiveComponents<HEIN::EncounterTriggerComponent>())
        {
            if (enc != nullptr && enc->IsEnabled() && !enc->HasTriggered())
            {
                if (enc->CheckAndTrigger(gameContext, pTrans->GetPosition()))
                {
                    if (HEIN::Actor* owner = enc->GetOwner())
                    {
                        m_activeEncounterActorID = owner->GetID();
                    }
                    m_flowState = GameFlowState::Intro;
                    m_flowTimer = 0.0f;
                    m_hasPlayedIntro = true;
                    break;
                }
            }
        }
    }

    // Evaluate generic ScenePortalComponent triggers (active even in Ghost form so players can always exit freely).
    for (HEIN::ScenePortalComponent* portal : m_actorManager.GetActiveComponents<HEIN::ScenePortalComponent>())
    {
        if (portal != nullptr)
        {
            portal->UpdatePortalProximity(gameContext, player, m_isPlaying && !IsMatchEnded());
        }
    }

    // Evaluate generic InteractableSpawnerComponent actors (summoning statues, shrines, training totems).
    for (HEIN::InteractableSpawnerComponent* spawner : m_actorManager.GetActiveComponents<HEIN::InteractableSpawnerComponent>())
    {
        if (spawner != nullptr)
        {
            spawner->UpdateInteractable(gameContext, m_actorManager, player, m_isPlaying && !IsMatchEnded());
        }
    }

    // Drive any generic PhasedEncounterComponent (phase-by-phase locomotion -> combat progression).
    const bool isPlayerGhost = m_possessionSystem.IsGhost() || IsActorGhostMode(player);
    for (HEIN::PhasedEncounterComponent* director : m_actorManager.GetActiveComponents<HEIN::PhasedEncounterComponent>())
    {
        if (director != nullptr)
        {
            director->UpdateDirector(gameContext, m_actorManager, player, isPlayerGhost, m_isPlaying && !IsMatchEnded(), deltaTime);
        }
    }
}

void GameScene::ProcessSimulationPhase(GameContext& gameContext, float deltaTime)
{
    if (m_isPlaying)
    {
        // Game Flow State: Intro Sequence updates

        if (m_flowState == GameFlowState::Intro)
        {
            m_flowTimer += deltaTime;
            if (auto* enc = GetActiveEncounterComponent())
            {
                enc->FreezeEncounterActors(gameContext);
            }
            else if (auto* flowComp = GetGameFlowComponent())
            {
                flowComp->FreezeBossAndPlayer(gameContext);
            }

            if (auto* camera = GetActiveCameraController(gameContext))
            {
                if (auto* cinematic = dynamic_cast<HEIN::CinematicMode*>(camera->GetCurrentCameraMode()))
                {
                    float maxDur = 8.5f;
                    if (auto* enc = GetActiveEncounterComponent())
                    {
                        maxDur = enc->GetMaxDuration();
                    }
                    else if (auto* flowComp = GetGameFlowComponent())
                    {
                        maxDur = flowComp->GetIntroMaxDuration();
                    }

                    if (cinematic->IsFinished() || m_flowTimer >= maxDur)
                    {
                        if (auto* enc = GetActiveEncounterComponent())
                        {
                            enc->EndEncounter(gameContext);
                        }
                        ChangeFlowState(GameFlowState::Gameplay, gameContext);
                    }
                }
                else if (m_flowTimer >= 0.5f)
                {
                    if (auto* enc = GetActiveEncounterComponent())
                    {
                        enc->EndEncounter(gameContext);
                    }
                    ChangeFlowState(GameFlowState::Gameplay, gameContext);
                }
            }
        }
        else if (m_flowState == GameFlowState::Gameplay)
        {
            UpdateEncounterTriggersAndLockOn(gameContext, deltaTime);

            // - Fallback to central GameFlowStateMachineComponent if no EncounterTriggerComponent triggered
            if (!m_hasPlayedIntro && !m_possessionSystem.IsGhost())
            {
                if (auto* player = GetPlayerActor())
                {
                    if (!IsActorGhostMode(player))
                    {
                        auto* flowComp = GetGameFlowComponent();
                        const bool introEnabled = (flowComp != nullptr) ? flowComp->IsIntroCinematicEnabled() : true;
                        const float triggerDist = (flowComp != nullptr) ? flowComp->GetBossIntroTriggerDistance() : 30.0f;

                        if (introEnabled)
                        {
                            if (auto* enemy = GetEnemyActor())
                            {
                                auto* pTrans = player->GetComponent<HEIN::TransformComponent>();
                                auto* eTrans = enemy->GetComponent<HEIN::TransformComponent>();
                                if (pTrans && eTrans)
                                {
                                    DirectX::SimpleMath::Vector3 diff = pTrans->GetPosition() - eTrans->GetPosition();
                                    diff.y = 0.0f;
                                    float distSq = diff.LengthSquared();
                                    if (distSq <= triggerDist * triggerDist)
                                    {
                                        ChangeFlowState(GameFlowState::Intro, gameContext);
                                    }
                                    else
                                    {
                                        if (auto* bt = enemy->GetComponent<HEIN::BehaviourTreeComponent>())
                                        {
                                            bt->SetPaused(true);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        const float worldDt = deltaTime * m_possessionSystem.GetWorldTimeScale();
        SyncTransitCamera(gameContext);
        m_sceneWorld.StepSimulation(gameContext, worldDt);

        // Keep CameraController running at full unscaled framerate while the combat world is in slow motion.
        const float unscaledCameraMakeupDt = std::max(0.0f, deltaTime - worldDt);
        if (unscaledCameraMakeupDt > 0.0001f)
        {
            if (HEIN::CameraController* camera = GetActiveCameraController(gameContext))
            {
                SyncTransitCamera(gameContext);
                camera->Update(unscaledCameraMakeupDt);
            }
        }
    }
    else
    {
        // When paused/stopped, update hierarchies and dynamic sockets/bone links so Editor changes reflect live
        m_sceneWorld.StepPausedEditorPreview();
    }
    // Dynamic Camera Target Tracking
    HEIN::Actor* player = GetPlayerActor();
    if (player != nullptr)
    {
        auto* pTransform = player->GetComponent<HEIN::TransformComponent>();
        if (pTransform != nullptr)
        {
            DirectX::SimpleMath::Vector3 playerPos = pTransform->GetPosition();
            DirectX::SimpleMath::Vector3 targetPos = playerPos + DirectX::SimpleMath::Vector3(0.0f, GameConstants::Camera::TargetHeadVerticalOffset, 0.0f);
            auto* pModel = player->GetComponent<HEIN::SkinnedModelComponent>();
            if (pModel != nullptr)
            {
                DirectX::SimpleMath::Vector3 headPos = pModel->GetBoneWorldPosition(HEIN::HumanoidBone::HeadTop, pTransform->GetWorldMatrix());
                if (headPos != DirectX::SimpleMath::Vector3::Zero && (headPos - playerPos).LengthSquared() <= GameConstants::Camera::MaxValidHeadDistanceSq)
                {
                    targetPos = headPos;
                }
            }

auto* pSM = player->GetComponent<HEIN::CombatStateMachineComponent>();
float heightAboveRoot = targetPos.y - playerPos.y;
const auto* curConfig = pSM ? pSM->GetCurrentStateConfig() : nullptr;
bool isDodging = (curConfig && curConfig->IsDodgeState()) || (heightAboveRoot < 6.0f);
if (!isDodging && heightAboveRoot > 8.0f)
{
    m_standingCameraHeight = heightAboveRoot;
}
if (isDodging)
{
    // When dodging, maintain camera target at stable standing height above root position
    targetPos.y = pTransform->GetPosition().y + m_standingCameraHeight;
}
            m_targetPos = targetPos;
        }
    }
    // Update Projection Matrix from Active Camera FOV
    HEIN::CameraController* activeCamera = gameContext.mainCamera;
    if (activeCamera != nullptr)
    {
        D3D11_VIEWPORT viewport = gameContext.deviceResources.GetScreenViewport();
        float aspectRatio = static_cast<float>(viewport.Width) / static_cast<float>(viewport.Height);
        m_proj = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(activeCamera->GetFov(), aspectRatio, 0.1f, 5000.0f);
    }
}
void GameScene::ProcessLifecyclePhase(GameContext& gameContext, float deltaTime)
{
    // Health & Death Evaluation

HEIN::Actor* playerDiedActor = nullptr;
std::vector<HEIN::Actor*> enemyDiedActors;
std::vector<HEIN::ActorID> deadNonUiActorIDs;

for (const auto& pair : m_actorManager.GetAllActors())
{
    HEIN::Actor* currentActor = pair.second.get();
    if (!currentActor) continue;

    auto* health = currentActor->GetComponent<HEIN::HealthComponent>();
    if (health != nullptr && health->isDead())
    {
        if (currentActor->GetID() == m_playerID && !m_possessionSystem.IsGhost() && !IsActorGhostMode(currentActor))
        {
            playerDiedActor = currentActor;
        }
        else if (currentActor->GetID() == m_enemyID ||
                 (currentActor->GetComponent<HEIN::FactionComponent>() &&
                  (currentActor->GetComponent<HEIN::FactionComponent>()->GetFactionMask() & 2u) != 0u))
        {
            enemyDiedActors.push_back(currentActor);
        }
        else if (currentActor->GetID() != m_playerID &&
                 currentActor->GetID() != m_possessionSystem.GetVisualState().soulActorID &&
                 currentActor->GetActorType() != HEIN::ActorType::Ghost &&
                 currentActor->GetID() != m_victoryBannerID && currentActor->GetID() != m_backToTitleButtonID &&
                 currentActor->GetID() != m_gameOverBannerID && currentActor->GetID() != m_retryButtonID &&
                 currentActor->GetID() != m_possessionSystem.GetPossessPromptID() &&
                 currentActor->GetTag() != L"VictoryBanner" && currentActor->GetTag() != L"BackToTitleButton" &&
                 currentActor->GetTag() != L"GameOverBanner" && currentActor->GetTag() != L"RetryButton" &&
                 currentActor->GetTag() != L"PossessPrompt")
        {
            deadNonUiActorIDs.push_back(currentActor->GetID());
        }
    }
}

for (HEIN::ActorID deadID : deadNonUiActorIDs)
{
    m_actorManager.DestroyID(deadID);
}

if (!enemyDiedActors.empty())
{
    bool diedEnemyTriggersVictory = false;
    bool hasVictoryEncounterInScene = false;
    std::vector<HEIN::Actor*> destroyedEnemies;
    for (HEIN::Actor* enemyDiedActor : enemyDiedActors)
    {
        if (!enemyDiedActor) continue;
        // Let any actor with a Death combat state play its full death animation before despawning.
        if (auto* sm = enemyDiedActor->GetComponent<HEIN::CombatStateMachineComponent>())
        {
            if (const HEIN::StateConfig* deathCfg = sm->FindDeathConfig())
            {
                if (!sm->IsInDeathState())
                {
                    sm->ChangeState(deathCfg->stateName, 0.12f);
                    sm->ApplyPendingState();
                    continue;
                }
                if (!sm->HasFinishedDeathAnimation())
                {
                    continue;
                }
            }
        }
        if (auto* enc = enemyDiedActor->GetComponent<HEIN::EncounterTriggerComponent>())
        {
            if (enc->IsTriggerVictoryOnDeath())
            {
                diedEnemyTriggersVictory = true;
                hasVictoryEncounterInScene = true;
            }
        }
        destroyedEnemies.push_back(enemyDiedActor);
        m_actorManager.DestroyID(enemyDiedActor->GetID());
    }

    if (!destroyedEnemies.empty())
    {
        // Check remaining active victory triggers and living enemies
        bool livingVictoryTriggerRemains = false;
        for (HEIN::EncounterTriggerComponent* otherEnc : m_actorManager.GetActiveComponents<HEIN::EncounterTriggerComponent>())
        {
            if (!otherEnc || !otherEnc->IsTriggerVictoryOnDeath()) continue;
            HEIN::Actor* otherActor = otherEnc->GetOwner();
            if (!otherActor || !otherActor->IsActive()) continue;
            if (std::find(destroyedEnemies.begin(), destroyedEnemies.end(), otherActor) != destroyedEnemies.end()) continue;
            hasVictoryEncounterInScene = true;
            if (auto* hp = otherActor->GetComponent<HEIN::HealthComponent>())
            {
                if (!hp->isDead())
                {
                    livingVictoryTriggerRemains = true;
                    break;
                }
            }
        }

        bool shouldTriggerVictory = false;
        if (hasVictoryEncounterInScene)
        {
            // Only victory-flagged encounters can end an encounter map while bosses still live
            shouldTriggerVictory = diedEnemyTriggersVictory && !livingVictoryTriggerRemains;
        }
        else if (m_sceneConfig.triggerVictoryWhenAllHostilesDie)
        {
            // On pure skirmish maps, trigger victory only when no living hostile actors remain
            bool livingOpponentRemains = false;
            for (HEIN::FactionComponent* faction : m_actorManager.GetActiveComponents<HEIN::FactionComponent>())
            {
                if (!faction || (faction->GetFactionMask() & 2u) == 0u) continue;
                HEIN::Actor* otherActor = faction->GetOwner();
                if (!otherActor || !otherActor->IsActive()) continue;
                if (std::find(destroyedEnemies.begin(), destroyedEnemies.end(), otherActor) != destroyedEnemies.end()) continue;
                if (auto* hp = otherActor->GetComponent<HEIN::HealthComponent>())
                {
                    if (!hp->isDead())
                    {
                        livingOpponentRemains = true;
                        break;
                    }
                }
            }
            shouldTriggerVictory = !livingOpponentRemains;
        }

        if (shouldTriggerVictory && m_flowState != GameFlowState::Victory)
        {
            ChangeFlowState(GameFlowState::Victory, gameContext);
        }
    }
}
    if (m_flowState == GameFlowState::Victory || m_isVictory)
    {
        UpdateEndScreenFlow(gameContext, deltaTime, m_victoryTimer, false);
    }
    else if (m_flowState == GameFlowState::GameOver || m_isGameOver)
    {
        UpdateEndScreenFlow(gameContext, deltaTime, m_gameOverTimer, true);
    }

    // In RespawnOnDeath scenes (e.g. Training Ground), respawn cleanly instead of destroying bodies or showing "YOU DIED".
    if (playerDiedActor != nullptr)
    {
        if (auto* flowComp = GetGameFlowComponent(); flowComp && flowComp->IsRespawnOnDeathEnabled())
        {
            RespawnPlayerInScene(gameContext);
            m_actorManager.CleanUpDestroyedActors();
            return;
        }
    }

    // Handle Player Death -> Spawn Ghost & Destroy Current Body
    if (m_possessionSystem.UpdatePlayerDeathTransition(
        m_actorManager,
        playerDiedActor,
        GetEnemyActor(),
        deltaTime,
        [&](HEIN::Actor* ghost)
        {
            if (!ghost) return;
            m_playerID = ghost->GetID();
            gameContext.activeViewerActorID = m_playerID;
            if (auto* camera = GetActiveCameraController(gameContext))
            {
                SetupCameraModes(gameContext, camera, ghost->GetComponent<HEIN::SkinnedModelComponent>());
                camera->RequestSwitch(HEIN::CameraType::Spring);
                camera->ApplyRequest();
            }
        },
        [&]()
        {
            if (auto* flowComp = GetGameFlowComponent(); flowComp && flowComp->IsRespawnOnDeathEnabled())
            {
                RespawnPlayerInScene(gameContext);
                return;
            }
            if (m_flowState != GameFlowState::GameOver)
            {
                ChangeFlowState(GameFlowState::GameOver, gameContext);
            }
        }))
    {
        return;
    }

    m_actorManager.CleanUpDestroyedActors();
}
// --------------------------------------------------------------------------------------
// Render Phase Implementations
// --------------------------------------------------------------------------------------

void GameScene::RenderShadowPhase(GameContext& gameContext, ID3D11DeviceContext* context)
{
    SceneShadowPassDesc shadowDesc;
    shadowDesc.actorManager = &m_actorManager;
    shadowDesc.shadowSystem = &m_shadowSystem;
    shadowDesc.cameraView = (gameContext.mainCamera != nullptr) ? gameContext.mainCamera->GetView() : DirectX::SimpleMath::Matrix::Identity;
    shadowDesc.cameraFov = (gameContext.mainCamera != nullptr) ? gameContext.mainCamera->GetFov() : (DirectX::XM_PI / 4.0f);
    shadowDesc.skipRenderIfNoCaster = true;
    SceneRenderer::RenderShadowPass(gameContext, context, shadowDesc);
}

void GameScene::RenderMainPassPhase(GameContext& gameContext, ID3D11DeviceContext* context, const DirectX::SimpleMath::Matrix& view)
{
    const D3D11_VIEWPORT viewport = gameContext.deviceResources.GetScreenViewport();
    if (viewport.Height > 0.0f)
    {
        const float aspectRatio = viewport.Width / viewport.Height;
        const float fov = (gameContext.mainCamera != nullptr) ? gameContext.mainCamera->GetFov() : (DirectX::XM_PI / 4.0f);
        m_proj = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(fov, aspectRatio, 0.1f, 5000.0f);
    }

    const bool prevShowColliders = gameContext.showColliders;
    if (m_hitboxDebugScope == HitboxDebugScope::AllColliders)
    {
        gameContext.showColliders = true;
    }

    SceneMainPassDesc mainDesc;
    mainDesc.actorManager = &m_actorManager;
    mainDesc.shadowSystem = &m_shadowSystem;
    mainDesc.postProcessSystem = &m_postProcessSystem;
    mainDesc.hdrTarget = &m_postProcessSystem.GetStandaloneHDRTarget();
    mainDesc.skybox = m_skybox.get();
    mainDesc.outputRTV = gameContext.deviceResources.GetRenderTargetView();
    mainDesc.outputDSV = gameContext.deviceResources.GetDepthStencilView();
    mainDesc.viewport = viewport;
    mainDesc.view = view;
    mainDesc.proj = m_proj;
    mainDesc.clearOutputRTVBeforePostProcess = true;
    mainDesc.draw2D = true;
    mainDesc.drawDebugBefore2D = false;
    mainDesc.flushDebugCollision = true;
    mainDesc.clearDebugCollisionWhenEmpty = true;

    mainDesc.onQueueOverlayWireframes = [&]()
    {
        gameContext.showColliders = prevShowColliders;
        if (gameContext.debugCollisionRenderer == nullptr) return;

        // Queue boss intro trigger range volume when debug display is active
        if (m_hitboxDebugScope != HitboxDebugScope::Off || gameContext.showColliders || gameContext.isSceneViewPass)
        {
            if (auto* flowComp = GetGameFlowComponent())
            {
                if (flowComp->IsDrawDebugTriggerRange())
                {
                    flowComp->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, m_proj);
                }
            }
        }

        if (m_hitboxDebugScope == HitboxDebugScope::ActiveAttacksOnly)
        {
            // Smart Hitbox Mode: queue only active weapon hitboxes during attack swings
            gameContext.showColliders = true;
            for (const auto& [id, actor] : m_actorManager.GetAllActors())
            {
                if (!actor || !actor->IsActive()) continue;
                auto* dealer = actor->GetComponent<HEIN::DamageDealerComponent>();
                if (!dealer || !dealer->IsActive()) continue;

                if (auto* obb = actor->GetComponent<HEIN::OBBColliderComponent>())
                    obb->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, m_proj);
                if (auto* cap = actor->GetComponent<HEIN::CapsuleColliderComponent>())
                    cap->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, m_proj);
                if (auto* sph = actor->GetComponent<HEIN::SphereColliderComponent>())
                    sph->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, m_proj);
                if (auto* skel = actor->GetComponent<HEIN::SkeletalColliderComponent>())
                    skel->Draw(gameContext, DirectX::SimpleMath::Matrix::Identity, view, m_proj);
            }
            gameContext.showColliders = prevShowColliders;
        }
    };

    SceneRenderer::RenderMainPass(gameContext, context, mainDesc);
    gameContext.showColliders = prevShowColliders;
}

// --------------------------------------------------------------------------------------
// Editor & Scene Management
// --------------------------------------------------------------------------------------

void GameScene::OpenEditor()
{
    if (!m_debugDisplay)
    {
        m_debugDisplay = std::make_unique<HEIN::DebugDisplayController>();
        m_debugDisplay->Initialize();
    }
}

void GameScene::UnloadEditor(GameContext& gameContext)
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

void GameScene::HandleEditorActions(GameContext& gameContext)
{
    if (!m_debugDisplay) return;
    HEIN::EditorAction uiAction = m_debugDisplay->GetUIAction();

    if (uiAction == HEIN::EditorAction::PlayPressed)
    {
        m_isPlaying = true;
        if (!gameContext.isEditorApplication)
        {
            UnloadEditor(gameContext);
            return;
        }
        // In editor application: preserve dockable viewport layout so Scene View remains active and responsive
    }
    else if (!m_debugDisplay->isVisible())
    {
        m_isPlaying = true;
        if (!gameContext.isEditorApplication)
        {
            UnloadEditor(gameContext);
            return;
        }
    }

    else if (uiAction == HEIN::EditorAction::StopPressed)
    {
        m_isPlaying = false;
        m_isGameViewFocused = false;
        gameContext.isGameViewFocused = false;
        if (auto* audio = AudioSystem::GetInstance())
        {
            audio->ResetAllDucking();
            audio->StopAllLoopingSFX();
            audio->StopBGM(0.0f);
        }
    }

    else if (uiAction == HEIN::EditorAction::LoadPressed)
    {
        nlohmann::json j;
        if (HEIN::SceneFileHelper::OpenJSONFileDialog(gameContext.deviceResources.GetWindow(), j))
        {
            if (auto* audio = AudioSystem::GetInstance())
            {
                audio->ResetAllDucking();
                audio->StopAllLoopingSFX();
                audio->StopBGM(0.0f);
            }

            gameContext.mainCamera = nullptr;
            m_actorManager.Deserialize(j);
            m_actorManager.InitializeAfterDeserialize(gameContext);
            PostSceneLoadInit(gameContext);
            m_isPlaying = true;
        }
    }
    else if (uiAction == HEIN::EditorAction::LoadSceneAssetRequested)
    {
        const std::string& scenePath = m_debugDisplay->GetDebugUI().GetRequestedSceneAssetPath();
        nlohmann::json j;
        if (!scenePath.empty() && HEIN::SceneFileHelper::LoadJSONFromCandidates({ scenePath }, j))
        {
            if (auto* audio = AudioSystem::GetInstance())
            {
                audio->ResetAllDucking();
                audio->StopAllLoopingSFX();
                audio->StopBGM(0.0f);
            }

            gameContext.mainCamera = nullptr;
            m_actorManager.ClearAllActors();
            m_actorManager.Deserialize(j);
            m_actorManager.InitializeAfterDeserialize(gameContext);
            PostSceneLoadInit(gameContext);
            m_isPlaying = false;
        }
    }
    else if (uiAction == HEIN::EditorAction::NewScenePressed)
    {
        if (auto* audio = AudioSystem::GetInstance())
        {
            audio->ResetAllDucking();
            audio->StopAllLoopingSFX();
            audio->StopBGM(0.0f);
        }

        gameContext.mainCamera = nullptr;
        m_actorManager.ClearAllActors();
        m_playerID = HEIN::INVALID_ACTOR_ID;
        m_enemyID = HEIN::INVALID_ACTOR_ID;
        m_cameraID = HEIN::INVALID_ACTOR_ID;
    }
    else if (uiAction == HEIN::EditorAction::SavePressed)
    {
        const std::string serialized = SerializeSanitizedScene();
        HEIN::SceneFileHelper::SaveJSONFileDialog(
            gameContext.deviceResources.GetWindow(),
            serialized,
            { HEIN::SceneFileHelper::ResolveDataWritePath(m_sceneConfig.sceneFileName) }
        );
    }
    else if (uiAction == HEIN::EditorAction::AutoSavePressed)
    {
        const std::string serialized = SerializeSanitizedScene();
        HEIN::SceneFileHelper::WriteTextToPaths(serialized, { HEIN::SceneFileHelper::ResolveDataWritePath(m_sceneConfig.sceneFileName) });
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

std::string GameScene::SerializeSanitizedScene()
{
    // Remember the active player's live control flags before sanitizing, because SanitizeVesselsForSave turns off input and occupation for clean disk saves.
    HEIN::Actor* player = GetPlayerActor();
    auto* playerInput = player ? player->GetComponent<HEIN::PlayerInputComponent>() : nullptr;
    auto* playerPossessable = player ? player->GetComponent<HEIN::PossessableComponent>() : nullptr;
    const bool wasInputEnabled = playerInput ? playerInput->IsInputEnabled() : false;
    const bool wasOccupied = playerPossessable ? playerPossessable->IsOccupied() : false;
    const bool wasRegistered = playerPossessable ? playerPossessable->IsRegistered() : false;

    HEIN::AnimatorComponent::SaveAllLinkedStanceProfiles(m_actorManager);
    HEIN::PossessionSystem::SanitizeVesselsForSave(m_actorManager);
    const std::string serialized = m_actorManager.Serialize().dump(4);

    if (playerInput)
    {
        playerInput->SetInputEnabled(wasInputEnabled);
    }
    if (playerPossessable)
    {
        playerPossessable->SetOccupied(wasOccupied);
        playerPossessable->SetRegistered(wasRegistered);
    }

    return serialized;
}

void GameScene::LoadSceneData(GameContext& gameContext)
{
    const std::vector<std::string> candidates = {
        m_sceneConfig.sceneRelativePath
    };

    nlohmann::json j;
    if (HEIN::SceneFileHelper::LoadJSONFromCandidates(candidates, j))
    {
        m_actorManager.ClearAllActors();
        m_actorManager.Deserialize(j);
        m_actorManager.InitializeAfterDeserialize(gameContext);
    }
}

// --------------------------------------------------------------------------------------
// Entity & Component Accessors
// --------------------------------------------------------------------------------------

HEIN::Actor* GameScene::GetPlayerActor()
{
    HEIN::Actor* player = m_actorManager.GetActor(m_playerID);
    if (player)
    {
        const auto* faction = player->GetComponent<HEIN::FactionComponent>();
        const bool isPlayerFaction = (faction && (faction->GetFactionMask() & 1u) != 0u && faction->IsTargetable());
        if (m_possessionSystem.IsGhost() || isPlayerFaction || player->GetComponent<HEIN::PlayerInputComponent>())
        {
            return player;
        }
    }

    // Always prefer an explicitly authored starting Player actor before Ghost or generic vessel fallbacks
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* cand = pair.second.get();
        if (!cand || IsActorGhostMode(cand) || cand->GetComponent<HEIN::BehaviourTreeComponent>()) continue;
        if (cand->GetActorType() == HEIN::ActorType::Player)
        {
            m_playerID = pair.first;
            return cand;
        }
    }

    // If no physical ActorType::Player is authored, allow starting directly in Soul Form via an authored Ghost actor
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* cand = pair.second.get();
        if (!cand || !IsActorGhostMode(cand) || cand->GetComponent<HEIN::BehaviourTreeComponent>()) continue;
        if (cand->GetComponent<HEIN::PlayerInputComponent>())
        {
            m_playerID = pair.first;
            return cand;
        }
    }

    // Prefer an active, targetable actor configured with faction bit 0 (Player/Ally)
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* cand = pair.second.get();
        if (!cand || IsActorGhostMode(cand) || cand->GetComponent<HEIN::BehaviourTreeComponent>()) continue;
        if (const auto* faction = cand->GetComponent<HEIN::FactionComponent>())
        {
            if ((faction->GetFactionMask() & 1u) != 0u && faction->IsTargetable())
            {
                m_playerID = pair.first;
                return cand;
            }
        }
    }

    // Fallback for legacy scene loads: actor carrying enabled PlayerInputComponent
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* cand = pair.second.get();
        if (!cand || IsActorGhostMode(cand) || cand->GetComponent<HEIN::BehaviourTreeComponent>()) continue;
        if (const auto* input = cand->GetComponent<HEIN::PlayerInputComponent>())
        {
            if (input->IsInputEnabled())
            {
                m_playerID = pair.first;
                return cand;
            }
        }
    }

    // Fallback: select the first possessable non-hostile vessel as starting body
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* cand = pair.second.get();
        if (!cand || IsActorGhostMode(cand) || cand->GetComponent<HEIN::BehaviourTreeComponent>()) continue;
        if (cand->GetComponent<HEIN::PossessableComponent>())
        {
            m_playerID = pair.first;
            return cand;
        }
    }

    return nullptr;
}

HEIN::Actor* GameScene::GetEnemyActor()
{
    HEIN::Actor* enemy = m_actorManager.GetActor(m_enemyID);
    if (!enemy)
    {
        // Prefer an actor carrying EncounterTriggerComponent (boss encounter) so road minions never hijack boss flow.
        HEIN::Actor* fallbackHostile = nullptr;
        HEIN::ActorID fallbackID = HEIN::INVALID_ACTOR_ID;
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            HEIN::Actor* cand = pair.second.get();
            if (!cand) continue;
            if (cand->GetComponent<HEIN::EncounterTriggerComponent>())
            {
                enemy = cand;
                m_enemyID = pair.first;
                break;
            }
            if (!fallbackHostile)
            {
                const auto* faction = cand->GetComponent<HEIN::FactionComponent>();
                const bool isOpposingFaction = (faction && (faction->GetFactionMask() & 2u) != 0u);
                if (isOpposingFaction || cand->GetComponent<HEIN::BehaviourTreeComponent>())
                {
                    fallbackHostile = cand;
                    fallbackID = pair.first;
                }
            }
        }
        if (!enemy && fallbackHostile)
        {
            enemy = fallbackHostile;
            m_enemyID = fallbackID;
        }
    }
    return enemy;
}

HEIN::CameraController* GameScene::GetActiveCameraController(GameContext& gameContext)
{
    HEIN::Actor* cameraActor = m_actorManager.GetActor(m_cameraID);
    if (cameraActor != nullptr)
    {
        auto* cam = cameraActor->GetComponent<HEIN::CameraController>();
        if (cam != nullptr)
        {
            gameContext.mainCamera = cam;
            return cam;
        }
    }
    // Dynamic search for any entity equipped with a CameraController
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        if (auto* cam = pair.second->GetComponent<HEIN::CameraController>())
        {
            m_cameraID = pair.first;
            gameContext.mainCamera = cam;
            return cam;
        }
    }
    gameContext.mainCamera = nullptr;
    return nullptr;
}
// --------------------------------------------------------------------------------------
// Camera Modes Registration
// --------------------------------------------------------------------------------------
void GameScene::SetupCameraModes(GameContext& gameContext, HEIN::CameraController* cameraComp, HEIN::SkinnedModelComponent* modelPointer)
{
    if (!cameraComp) return;
    gameContext.mainCamera = cameraComp;
    HEIN::Actor* player = GetPlayerActor();
    if (player != nullptr)
    {
        auto* playerTransform = player->GetComponent<HEIN::TransformComponent>();
        // Safe defensive null checks against uninitialized models/transforms
        if (playerTransform != nullptr)
        {
            DirectX::SimpleMath::Vector3 playerPos = playerTransform->GetPosition();
            m_targetPos = playerPos + DirectX::SimpleMath::Vector3(0.0f, GameConstants::Camera::TargetHeadVerticalOffset, 0.0f);
            if (modelPointer != nullptr)
            {
                modelPointer->Update(0.0f);
                DirectX::SimpleMath::Vector3 headPos = modelPointer->GetBoneWorldPosition(HEIN::HumanoidBone::HeadTop, playerTransform->GetWorldMatrix());
                if (headPos != DirectX::SimpleMath::Vector3::Zero && (headPos - playerPos).LengthSquared() <= GameConstants::Camera::MaxValidHeadDistanceSq)
                {
                    m_targetPos = headPos;
                }
            }
        }
        cameraComp->ClearRegisteredCameras();
        cameraComp->RegisterCamera(
            HEIN::CameraType::Spring,
            [this]()
            {
                return std::make_unique<HEIN::SpringCameraMode>(
                    &m_actorManager, m_playerID, &m_targetPos);
            }
        );
        cameraComp->RegisterCamera(

            HEIN::CameraType::LockOn,
            [this]()
            {
                HEIN::ActorID enemyId = m_enemyID;
                if (enemyId == HEIN::INVALID_ACTOR_ID || m_actorManager.GetActor(enemyId) == nullptr)
                {
                    HEIN::Actor* enemy = GetEnemyActor();
                    if (enemy)
                    {
                        enemyId = enemy->GetID();
                    }
                }
                HEIN::ActorID playerId = m_playerID;
                if (playerId == HEIN::INVALID_ACTOR_ID || m_actorManager.GetActor(playerId) == nullptr)
                {
                    HEIN::Actor* player = GetPlayerActor();
                    if (player)
                    {
                        playerId = player->GetID();
                    }
                }
                return std::make_unique<HEIN::LockOnCameraMode>(
                    &m_actorManager, playerId, enemyId);
            }

        );
        cameraComp->RegisterCamera(
            HEIN::CameraType::Transit,
            [this]()
            {
                return std::make_unique<HEIN::TransitCameraMode>(&m_actorManager);
            }
        );
        cameraComp->RegisterCamera(
            HEIN::CameraType::Cinematic,
            [this, cameraComp]()
            {
                auto cinematic = std::make_unique<HEIN::CinematicMode>(
                    &m_actorManager, m_enemyID, m_targetPos);
                if (cameraComp && cameraComp->HasSavedCinematicTracks())
                {
                    cinematic->DeserializeTracks(cameraComp->GetSavedCinematicTracks());
                }
                else if (auto* enemy = GetEnemyActor())
                {
                    if (auto* player = GetPlayerActor())
                    {
                        auto* eTrans = enemy->GetComponent<HEIN::TransformComponent>();
                        auto* pTrans = player->GetComponent<HEIN::TransformComponent>();
                        if (eTrans && pTrans)
                        {
                            float enemyHeight = 18.0f;
                            if (const auto* col = enemy->GetComponent<HEIN::CapsuleColliderComponent>())
                            {
                                enemyHeight = std::max(8.0f, col->GetHeight() + col->GetRadius() * 2.0f);
                            }
                            cinematic->GenerateActorRevealTrack("Boss_Intro", eTrans->GetPosition(), pTrans->GetPosition(), enemyHeight);
                            cameraComp->SetSavedCinematicTracks(cinematic->SerializeTracks());
                        }
                    }
                }
                return cinematic;
            }
        );
    }
    HEIN::CameraType initialType = cameraComp->GetSavedCameraType().value_or(HEIN::CameraType::Spring);
    cameraComp->SetFirstCamera(initialType);
}
void GameScene::PostSceneLoadInit(GameContext& gameContext)
{
    m_hasPlayedIntro = false;
    if (auto* flowComp = GetGameFlowComponent())
    {
        flowComp->SetHasPlayedIntro(false);
    }
    // Destroy any lingering victory or game over UI actors from previous runs

    // Ensure victory, game over, and pause UI elements are hidden at match start but preserved in memory.
    auto victoryAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "VictoryBanner", L"VictoryBanner");
    if (victoryAct) { victoryAct->SetVisible(false); victoryAct->SetActive(false); m_victoryBannerID = victoryAct->GetID(); }
    else m_victoryBannerID = HEIN::INVALID_ACTOR_ID;

    auto gameOverAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "GameOverBanner", L"GameOverBanner");
    if (gameOverAct) { gameOverAct->SetVisible(false); gameOverAct->SetActive(false); m_gameOverBannerID = gameOverAct->GetID(); }
    else m_gameOverBannerID = HEIN::INVALID_ACTOR_ID;

    auto backBtnAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "BackToTitleButton", L"BackToTitleButton");
    if (backBtnAct) { backBtnAct->SetVisible(false); backBtnAct->SetActive(false); m_backToTitleButtonID = backBtnAct->GetID(); }
    else m_backToTitleButtonID = HEIN::INVALID_ACTOR_ID;

    auto retryBtnAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "RetryButton", L"RetryButton");
    if (retryBtnAct) { retryBtnAct->SetVisible(false); retryBtnAct->SetActive(false); m_retryButtonID = retryBtnAct->GetID(); }
    else m_retryButtonID = HEIN::INVALID_ACTOR_ID;

    auto pauseBannerAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "PauseBanner", L"PauseBanner");
    if (pauseBannerAct) { pauseBannerAct->SetVisible(false); pauseBannerAct->SetActive(false); m_pauseBannerID = pauseBannerAct->GetID(); }
    else m_pauseBannerID = HEIN::INVALID_ACTOR_ID;

    auto resumeBtnAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "ResumeButton", L"ResumeButton");
    if (resumeBtnAct) { resumeBtnAct->SetVisible(false); resumeBtnAct->SetActive(false); m_resumeButtonID = resumeBtnAct->GetID(); }
    else m_resumeButtonID = HEIN::INVALID_ACTOR_ID;
    m_isPauseMenuOpen = false;
    m_hasInitialPlayerSpawnPos = false;
    m_initialActorSpawnPositions.clear();
    if (HEIN::Actor* startPlayer = GetPlayerActor())
    {
        if (const auto* startTrans = startPlayer->GetComponent<HEIN::TransformComponent>())
        {
            m_initialPlayerSpawnPos = startTrans->GetPosition();
            m_hasInitialPlayerSpawnPos = true;
        }
    }
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* actor = pair.second.get();
        if (!actor) continue;
        const bool isPlayerSide = (actor->GetID() == m_playerID) ||
                                  (actor->GetActorType() == HEIN::ActorType::Ghost) ||
                                  (actor->GetComponent<HEIN::PossessableComponent>() != nullptr);
        if (!isPlayerSide) continue;
        if (const auto* tr = actor->GetComponent<HEIN::TransformComponent>())
        {
            m_initialActorSpawnPositions[actor->GetID()] = tr->GetPosition();
        }
    }

    m_possessionSystem.RefreshPossessPromptActor(m_actorManager, m_isPlaying);

    // Ensure a data-bound "Ability.SoulSling" IconSlot exists on the scene HUD canvas (auto-upgrades legacy unbound slots).
    bool hasSoulSlingSlot = false;
    for (HEIN::UIComponent* uiComp : m_actorManager.GetActiveComponents<HEIN::UIComponent>())
    {
        if (!uiComp) continue;
        for (HEIN::UIElement& elem : uiComp->GetElements())
        {
            if (auto* icon = std::get_if<HEIN::UIIconData>(&elem.data))
            {
                if (icon->bindingKey == "Ability.SoulSling")
                {
                    hasSoulSlingSlot = true;
                    break;
                }
                if (elem.layout.id == "SoulSling")
                {
                    icon->bindingKey = "Ability.SoulSling";
                    hasSoulSlingSlot = true;
                    break;
                }
            }
        }
        if (hasSoulSlingSlot) break;
    }
    if (!hasSoulSlingSlot)
    {
        HEIN::Actor* hudHost = m_actorManager.GetActor(m_gameManagerID);
        if (!hudHost) hudHost = m_actorManager.GetActorByName(L"GameManager");
        if (hudHost)
        {
            auto* uiComp = hudHost->GetComponent<HEIN::UIComponent>();
            if (!uiComp) uiComp = hudHost->AddComponent<HEIN::UIComponent>();
            if (uiComp)
            {
                uiComp->AddIconSlot("SoulSling", { 48.0f, 588.0f }, { 68.0f, 68.0f }, "Q", "", "Ability.SoulSling");
            }
            m_actorManager.InvalidateComponentCache();
        }
    }

    // Ensure a ContextualHintComponent exists on GameManager so non-blocking Soul-Whisper prompts work out of the box.
    bool hasContextualHint = false;
    for (HEIN::ContextualHintComponent* hintComp : m_actorManager.GetActiveComponents<HEIN::ContextualHintComponent>())
    {
        if (hintComp)
        {
            hintComp->ResetProgress();
            hasContextualHint = true;
        }
    }
    if (!hasContextualHint)
    {
        HEIN::Actor* hudHost = m_actorManager.GetActor(m_gameManagerID);
        if (!hudHost) hudHost = m_actorManager.GetActorByName(L"GameManager");
        if (hudHost)
        {
            if (auto* hintComp = hudHost->AddComponent<HEIN::ContextualHintComponent>())
            {
                hintComp->Start();
            }
            m_actorManager.InvalidateComponentCache();
        }
    }
    // Reset health and invincibility on all loaded actors for fresh gameplay state
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        if (HEIN::Actor* actor = pair.second.get())
        {
            if (auto* health = actor->GetComponent<HEIN::HealthComponent>())
            {
                health->SetCurrentHealth(health->GetMaxHealth());
                health->SetGameplayInvincible(false);
            }
        }
    }
    // Re-establish "Glue" Connections
    HEIN::Actor* player = GetPlayerActor();
    HEIN::Actor* enemy = GetEnemyActor();
    HEIN::CameraController* camera = GetActiveCameraController(gameContext);

    if (player != nullptr)
    {
        const bool startsAsGhost = IsActorGhostMode(player);
        m_playerID = player->GetID();
        gameContext.activeViewerActorID = m_playerID;
        m_possessionSystem.ClearTransitionState();
        m_possessionSystem.SetGhostState(startsAsGhost);

        auto* playerFaction = player->GetComponent<HEIN::FactionComponent>();
        if (!playerFaction) playerFaction = player->AddComponent<HEIN::FactionComponent>();
        playerFaction->SetFactionMask(1u);
        playerFaction->SetHostileMask(startsAsGhost ? 0u : 2u);
        playerFaction->SetTargetable(true);
        playerFaction->SetLockOnOffset(DirectX::SimpleMath::Vector3(0.0f, 8.0f, 0.0f));

        if (startsAsGhost)
        {
            player->SetActive(true);
            player->SetVisible(true);
            if (auto* model = player->GetComponent<HEIN::SkinnedModelComponent>())
            {
                model->SetVisible(true);
                model->SetGhostMode(true);
            }
            if (auto* rb = player->GetComponent<HEIN::RigidBodyComponent>())
            {
                rb->SetKinematic(false);
                rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
            }
            if (auto* anim = player->GetComponent<HEIN::AnimatorComponent>())
            {
                if (anim->GetPoseSourceType() == HEIN::PoseSourceType::MotionMatching)
                {
                    anim->SetLocomotionDriven(true);
                }
            }
        }

        if (auto* input = player->GetComponent<HEIN::PlayerInputComponent>())
        {
            input->SetInputEnabled(true);
        }

        if (auto* health = player->GetComponent<HEIN::HealthComponent>())
        {
            if (startsAsGhost)
            {
                health->SetMaxHealth(1.0f);
                health->SetCurrentHealth(1.0f);
            }
            else
            {
                health->SetCurrentHealth(health->GetMaxHealth());
            }
            health->SetGameplayInvincible(false);
        }

        // If this actor is a possessable vessel, mark it as occupied and registered for Soul Slingshot swaps
        if (auto* possessable = player->GetComponent<HEIN::PossessableComponent>())
        {
            possessable->SetOccupied(true);
            m_possessionSystem.RegisterVessel(player);
            playerFaction->RemoveTargetLock(possessable);
        }
        if (auto* playerSm = player->GetComponent<HEIN::CombatStateMachineComponent>())
        {
            playerSm->SetSimulationEnabled(!startsAsGhost);
        }
        if (auto* playerCm = player->GetComponent<HEIN::CharacterMovementComponent>())
        {
            playerCm->SetMovementEnabled(true);
            if (startsAsGhost)
            {
                // Keep auto-locomotion enabled so CharacterMovementComponent drives LocomotionDriven(true) without a CombatFSM.
                playerCm->SetAutoCrossfadeLocomotion(true);
                playerCm->SetAllowLockOnFacing(false);
            }
        }

        // Ensure player's ActiveViewerOnly HUD canvas is visible
        if (auto* uiComp = player->GetComponent<HEIN::UIComponent>())
        {
            if (uiComp->GetHudVisibilityMode() == HEIN::HudVisibilityMode::ActiveViewerOnly)
            {
                uiComp->SetVisible(true);
            }
        }

        // Ensure dormant possessable vessels remain authored-targetable but locked out until possessed
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            HEIN::Actor* other = pair.second.get();
            if (!other || other == player) continue;
            if (auto* vPossessable = other->GetComponent<HEIN::PossessableComponent>())
            {
                auto* vFaction = other->GetComponent<HEIN::FactionComponent>();
                if (!vFaction) vFaction = other->AddComponent<HEIN::FactionComponent>();
                vFaction->SetFactionMask(1u);
                vFaction->SetHostileMask(2u);
                vFaction->SetTargetable(true);
                vFaction->AddTargetLock(vPossessable);
                vPossessable->SetOccupied(false);
                if (auto* vInput = other->GetComponent<HEIN::PlayerInputComponent>())
                {
                    vInput->SetInputEnabled(false);
                }
            }
        }

        // Any pre-placed standby Ghost actors (other than a starting Soul player) are kept dormant until needed
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            HEIN::Actor* cand = pair.second.get();
            if (cand && cand != player && IsActorGhostMode(cand))
            {
                auto* gFaction = cand->GetComponent<HEIN::FactionComponent>();
                if (!gFaction) gFaction = cand->AddComponent<HEIN::FactionComponent>();
                gFaction->SetFactionMask(1u);
                gFaction->SetHostileMask(0u);
                gFaction->SetTargetable(false);
                if (auto* model = cand->GetComponent<HEIN::SkinnedModelComponent>())
                {
                    model->SetGhostMode(true);
                }
                cand->SetActive(false);
                cand->SetVisible(false);
                if (auto* rb = cand->GetComponent<HEIN::RigidBodyComponent>())
                {
                    rb->SetKinematic(true);
                    rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
                }
            }
        }

        // Any unpossessed vessel in the level is put into dormant sleep mode (render only, shut other functions until possessed)
        for (const auto& pair : m_actorManager.GetAllActors())
        {
            HEIN::Actor* actor = pair.second.get();
            if (!actor || actor == player) continue;
            if (auto* possessable = actor->GetComponent<HEIN::PossessableComponent>())
            {
                if (!possessable->IsOccupied())
                {
                    // Keep visible for rendering, but deactivate ActiveViewerOnly HUD canvases
                    if (auto* uiComp = actor->GetComponent<HEIN::UIComponent>())
                    {
                        if (uiComp->GetHudVisibilityMode() == HEIN::HudVisibilityMode::ActiveViewerOnly)
                        {
                            uiComp->SetVisible(false);
                        }
                    }
                    // Disable procedural foot IK on dormant vessels
                    if (auto* animator = actor->GetComponent<HEIN::AnimatorComponent>())
                    {
                        animator->SetIKEnabled(false);
                    }
                    // Put rigidbody into kinematic sleep so physics collisions don't tick
                    if (auto* rb = actor->GetComponent<HEIN::RigidBodyComponent>())
                    {
                        rb->SetKinematic(true);
                        rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
                    }
                    // Ensure vessel is invincible while dormant
                    if (auto* health = actor->GetComponent<HEIN::HealthComponent>())
                    {
                        health->SetGameplayInvincible(true);
                    }
                    // Pause combat FSM and movement so they do not overwrite the dormant vessel animation
                    if (auto* sm = actor->GetComponent<HEIN::CombatStateMachineComponent>())
                    {
                        sm->SetSimulationEnabled(false);
                    }
                    if (auto* cm = actor->GetComponent<HEIN::CharacterMovementComponent>())
                    {
                        cm->SetMovementEnabled(false);
                    }
                    // Play the vessel's configured dormant animation (defaults to Idle)
                    possessable->ApplyDormantAnimation(0.0f);
                }
            }
        }

        // Ensure unified CombatBlackBoard exists; preserve mana/ranged archetypes when configured
        auto* pbb = player->GetComponent<HEIN::CombatBlackBoard>();
        if (!pbb)
        {
            pbb = player->AddComponent<HEIN::CombatBlackBoard>();
        }
        if (!pbb->useMana)
        {
            pbb->hasGuardCapability = true;
            pbb->useStamina = true;
        }
        else if (!player->GetComponent<HEIN::ProjectileEmitterComponent>())
        {
            player->AddComponent<HEIN::ProjectileEmitterComponent>(&m_actorManager);
        }

        if (!player->GetComponent<HEIN::PlayerInputComponent>())
            player->AddComponent<HEIN::PlayerInputComponent>(&m_actorManager);
        if (!player->GetComponent<HEIN::CharacterMovementComponent>())
            player->AddComponent<HEIN::CharacterMovementComponent>();
        if (!player->GetComponent<HEIN::ShockwaveEmitterComponent>())

            player->AddComponent<HEIN::ShockwaveEmitterComponent>(&m_actorManager);
        if (!player->GetComponent<HEIN::ParticleComponent>())
        {
            auto* pVFX = player->AddComponent<HEIN::ParticleComponent>();
            pVFX->LoadAsset("Resources/Data/VFX/CombatImpact.json");
        }
    }

    if (enemy != nullptr)
    {
        m_enemyID = enemy->GetID();
    }

    // Initialize every enemy and AI actor placed in the scene so multi-enemy battles work uniformly
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* candidate = pair.second.get();
        if (!candidate || candidate == player || candidate->GetComponent<HEIN::PossessableComponent>()) continue;
        const auto* candidateBB = candidate->GetComponent<HEIN::CombatBlackBoard>();
        const bool isEnemyActor = (candidate == enemy ||
            candidate->GetActorType() == HEIN::ActorType::Enemy ||
            candidate->GetComponent<HEIN::BehaviourTreeComponent>() != nullptr ||
            (candidateBB && candidateBB->UsesMultiParryStagger()));
        if (!isEnemyActor) continue;

        auto* enemyFaction = candidate->GetComponent<HEIN::FactionComponent>();
        if (!enemyFaction)
        {
            enemyFaction = candidate->AddComponent<HEIN::FactionComponent>();
            enemyFaction->SetLockOnOffset(DirectX::SimpleMath::Vector3(0.0f, 10.0f, 0.0f));
        }
        if (enemyFaction->GetFactionMask() == 0u)
        {
            enemyFaction->SetFactionMask(2u);
            enemyFaction->SetHostileMask(1u);
        }
        enemyFaction->SetTargetable(true);

        if (auto* health = candidate->GetComponent<HEIN::HealthComponent>())
        {
            health->SetCurrentHealth(health->GetMaxHealth());
            health->SetGameplayInvincible(false);
        }
        if (auto* rb = candidate->GetComponent<HEIN::RigidBodyComponent>())
        {
            rb->SetKinematic(false);
            rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        }
        if (auto* cm = candidate->GetComponent<HEIN::CharacterMovementComponent>())
        {
            cm->ClearImpulse();
        }
        if (auto* combat = candidate->GetComponent<HEIN::CombatStateMachineComponent>())
        {
            combat->ChangeState("Idle");
        }
        else if (auto* animator = candidate->GetComponent<HEIN::AnimatorComponent>())
        {
            if (animator->HasAnimation("Idle"))
            {
                animator->ChangeAnimation("Idle");
            }
        }

        auto* bb = candidate->GetComponent<HEIN::CombatBlackBoard>();
        if (!bb)
        {
            bb = candidate->AddComponent<HEIN::CombatBlackBoard>();
        }
        // Respect each actor's serialized HasMultiParryStagger so Minions stagger on 1 parry while Bosses/Elites require 2+.
        if (auto* bt = candidate->GetComponent<HEIN::BehaviourTreeComponent>())
        {
            if (auto* trans = candidate->GetComponent<HEIN::TransformComponent>())
            {
                bt->m_spawnPosition = trans->GetPosition();
                bt->m_hasSetSpawnPosition = true;
            }
        }

        if (!candidate->GetComponent<HEIN::CharacterMovementComponent>())
        {
            candidate->AddComponent<HEIN::CharacterMovementComponent>();
        }
        if (!candidate->GetComponent<HEIN::ShockwaveEmitterComponent>())
        {
            candidate->AddComponent<HEIN::ShockwaveEmitterComponent>(&m_actorManager);
        }
        if (!candidate->GetComponent<HEIN::ParticleComponent>())
        {
            auto* eVFX = candidate->AddComponent<HEIN::ParticleComponent>();
            eVFX->LoadAsset("Resources/Data/VFX/CombatImpact.json");
        }
        if (candidate->GetComponent<HEIN::SkinnedModelComponent>())
        {
            auto* animator = candidate->GetComponent<HEIN::AnimatorComponent>();
            if (!animator) animator = candidate->AddComponent<HEIN::AnimatorComponent>();
            if (animator) animator->SetEnableRootMotion(true);
        }
        if (player != nullptr)
        {
            HEIN::ActorFactory::SetupEnemyAI(candidate, &m_actorManager, player->GetID());
        }
    }
    // Re-link all socket attachment owners and child weapons dynamically across the scene
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* actor = pair.second.get();
        if (!actor) continue;
        if (auto* socketComp = actor->GetComponent<HEIN::SocketAttachmentComponent>())
        {
            HEIN::Actor* targetOwner = nullptr;
            if (!socketComp->GetOwnerTag().empty())
            {
                targetOwner = m_actorManager.GetActorByName(socketComp->GetOwnerTag());
            }
            if (!targetOwner && actor->GetParentID() != HEIN::INVALID_ACTOR_ID)
            {
                targetOwner = m_actorManager.GetActor(actor->GetParentID());
            }
            if (!targetOwner && player != nullptr && !actor->GetComponent<HEIN::BehaviourTreeComponent>())
            {
                targetOwner = player;
            }
            if (targetOwner != nullptr)
            {
                actor->SetOwnerID(targetOwner->GetID());
                socketComp->SetOwnerTag(targetOwner->GetTag());
                socketComp->Initialize(targetOwner->GetID(), socketComp->GetSocketName());
            }
        }
        else if (actor->GetParentID() != HEIN::INVALID_ACTOR_ID)
        {
            actor->SetOwnerID(actor->GetParentID());
        }
    }
    // Automatically link weapons to their wielder using hierarchy or type rather than hardcoded string names
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* actor = pair.second.get();
        if (!actor || !actor->GetComponent<HEIN::DamageDealerComponent>()) continue;
        if (actor->GetOwnerID() == HEIN::INVALID_ACTOR_ID || actor->GetOwnerID() == actor->GetID())
        {
            if (actor->GetParentID() != HEIN::INVALID_ACTOR_ID)
            {
                actor->SetOwnerID(actor->GetParentID());
            }
            else if (player != nullptr && !actor->GetComponent<HEIN::BehaviourTreeComponent>())
            {
                actor->SetOwnerID(player->GetID());
            }
        }
    }

    // Ensure every weapon actor in the scene has a ParticleComponent for slash trails
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* actor = pair.second.get();
        if (!actor || !actor->GetComponent<HEIN::DamageDealerComponent>()) continue;

        if (!actor->GetComponent<HEIN::ParticleComponent>())
        {
            auto* trail = actor->AddComponent<HEIN::ParticleComponent>(&m_actorManager);
            trail->LoadAsset("Resources/Data/VFX/GoldenSlashTrail.json");
            trail->AutoFitOffsetsFromWeapon();
        }
    }

    // Ensure any actor with TerrainComponent also has a TerrainColliderComponent for physical collisions
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        if (pair.second && pair.second->GetComponent<HEIN::TerrainComponent>())
        {
            if (!pair.second->GetComponent<HEIN::TerrainColliderComponent>())
            {
                auto* tc = pair.second->AddComponent<HEIN::TerrainColliderComponent>();
                tc->SetCollisionLayer(HEIN::CollisionLayer::Layer_Environment | HEIN::CollisionLayer::Layer_Ground);
                tc->SetCollisionMask(HEIN::CollisionLayer::Layer_All);
            }
        }
    }

    // Ensure Ghost actor has RigidBodyComponent and CapsuleColliderComponent to collide with TerrainComponent
    HEIN::Actor* ghostActor = nullptr;
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        if (pair.second && IsActorGhostMode(pair.second.get()))
        {
            ghostActor = pair.second.get();
            break;
        }
    }
    if (ghostActor != nullptr)
    {
        if (!ghostActor->GetComponent<HEIN::RigidBodyComponent>())
        {
            auto* rb = ghostActor->AddComponent<HEIN::RigidBodyComponent>();
            rb->Initialize(GameConstants::Ghost::PhysicsMass, true, false);
            rb->SetNeedsInitialSnap(false);
        }
        if (!ghostActor->GetComponent<HEIN::CapsuleColliderComponent>())
        {
            auto* col = ghostActor->AddComponent<HEIN::CapsuleColliderComponent>();
            col->Initialize(GameConstants::Ghost::ColliderRadius, GameConstants::Ghost::ColliderHeight);
            col->SetOffset(DirectX::SimpleMath::Vector3(0.0f, GameConstants::Ghost::ColliderVerticalOffset, 0.0f));
            col->SetTrigger(false);
            col->SetCollisionLayer(HEIN::CollisionLayer::Layer_Player);
            col->SetCollisionMask(HEIN::CollisionLayer::Layer_Environment | HEIN::CollisionLayer::Layer_Ground | HEIN::CollisionLayer::Layer_Wall);
        }
    }

    // Resolve GameManager from loaded level data (guarantees correct trigger distance and intro state)
    Actor* gmActor = m_actorManager.GetActorByName(L"GameManager");
    if (!gmActor)
    {
        gmActor = m_actorManager.CreateActor(L"GameManager");
        gmActor->SetActorType(ActorType::Default);
    }
    if (!gmActor->GetComponent<GameFlowStateMachineComponent>())
    {
        gmActor->AddComponent<GameFlowStateMachineComponent>();
    }
    SoundComponent* bgmSound = gmActor->GetComponent<SoundComponent>();
    if (!bgmSound)
    {
        bgmSound = gmActor->AddComponent<SoundComponent>();
    }
    if (bgmSound->GetCues().empty())
    {
        bgmSound->ApplyPreset("BGM");
    }
    m_gameManagerID = gmActor->GetID();
    if (auto* flowComp = gmActor->GetComponent<GameFlowStateMachineComponent>())
    {
        m_hasPlayedIntro = flowComp->HasPlayedIntro();
    }

    // Ensure actors with CombatStateMachineComponent or UIButtonComponent have default SoundComponent configurations
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        Actor* actor = pair.second.get();
        if (!actor) continue;

        if (auto* csm = actor->GetComponent<CombatStateMachineComponent>())
        {
            SoundComponent* combatSound = actor->GetComponent<SoundComponent>();
            if (!combatSound)
            {
                combatSound = actor->AddComponent<SoundComponent>();
            }
            if (combatSound->GetCues().empty())
            {
                combatSound->ApplyPreset("CombatCharacter");
            }
        }

        if (auto* uiComp = actor->GetComponent<UIComponent>())
        {
            if (uiComp->HasButtonWidget())
            {
                SoundComponent* btnSound = actor->GetComponent<SoundComponent>();
                if (!btnSound)
                {
                    btnSound = actor->AddComponent<SoundComponent>();
                }
                if (btnSound->GetCues().empty())
                {
                    btnSound->ApplyPreset("UIButton");
                }
            }
        }
    }

    // Call Start() on all loaded actors so components initialize and subscribe to Messenger
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        if (pair.second)
        {
            pair.second->Start();
        }
    }
    // Re-hook the camera modes to the loaded player model
    if (player != nullptr && camera != nullptr)
    {
        HEIN::SkinnedModelComponent* pModel = player->GetComponent<HEIN::SkinnedModelComponent>();
        SetupCameraModes(gameContext, camera, pModel);
    }
}
std::wstring GameScene::ResolveEndScreenFontPath() const
{
    std::wstring defaultFontPath;
    const auto discoveredFonts = HEIN::UIComponent::GetDiscoveredFontPaths();
    for (const auto& fontPath : discoveredFonts)
    {
        if (fontPath.find(L"Cinzel-Bold") != std::wstring::npos || fontPath.find(L"ITZorak") != std::wstring::npos)
        {
            defaultFontPath = fontPath;
            break;
        }
    }
    if (defaultFontPath.empty() && !discoveredFonts.empty())
    {
        defaultFontPath = discoveredFonts.front();
    }
    return defaultFontPath;
}

void GameScene::PrepareEndScreenActorAndCamera(GameContext& gameContext)
{
    // Transition active player into Idle state, clear all movement intent, and zero external impulses
    if (HEIN::Actor* player = GetPlayerActor())
    {
        if (auto* bb = player->GetComponent<HEIN::CombatBlackBoard>())
        {
            bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->isAttacking = false;
            bb->isJumping = false;
            bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
            bb->currentStance = HEIN::CombatStance::Idle;
        }
        if (auto* sm = player->GetComponent<HEIN::CombatStateMachineComponent>())
        {
            sm->ChangeState("Idle", 0.15f);
            sm->ApplyPendingState();
        }
        else if (auto* animator = player->GetComponent<HEIN::AnimatorComponent>())
        {
            if (animator->HasAnimation("Idle"))
            {
                animator->CrossfadeAnimation("Idle", 0.15f);
            }
        }
        if (auto* moveComp = player->GetComponent<HEIN::CharacterMovementComponent>())
        {
            moveComp->ClearImpulse();
        }
        if (auto* rb = player->GetComponent<HEIN::RigidBodyComponent>())
        {
            rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        }
    }

    // Disengage LockOn or Transit camera modes so camera returns smoothly to Spring mode
    if (auto* camera = GetActiveCameraController(gameContext))
    {
        const auto activeType = camera->GetCurrentCameraType();
        if (activeType == HEIN::CameraType::LockOn || activeType == HEIN::CameraType::Transit)
        {
            camera->RequestSwitch(HEIN::CameraType::Spring);
#if HEIN_WITH_EDITOR
            if (gameContext.isEditorApplication)
            {
                camera->ApplyRequest();
            }
#endif
        }
    }

    // Restore mouse cursor to absolute mode and ensure it is visible for UI interaction
#if HEIN_WITH_EDITOR
    if (gameContext.isEditorApplication)
    {
        m_isGameViewFocused = false;
        gameContext.isGameViewFocused = false;
    }
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
#endif
    ::SetCursor(::LoadCursor(nullptr, IDC_ARROW));
    try
    {
        DirectX::Mouse::Get().SetMode(DirectX::Mouse::MODE_ABSOLUTE);
    }
    catch (...)
    {
    }
    while (ShowCursor(TRUE) < 0);
}

void GameScene::ActivateEndScreenBanner(
    GameContext& /*gameContext*/,
    HEIN::ActorID& bannerID,
    const wchar_t* bannerName,
    const char* fallbackText,
    const DirectX::SimpleMath::Vector4& fallbackColor,
    const std::wstring& defaultFontPath
)
{
    const std::string actionId = HEIN::StringUtils::ToString(bannerName ? std::wstring(bannerName) : std::wstring());
    HEIN::Actor* bannerActor = m_actorManager.GetActor(bannerID);
    if (!bannerActor)
    {
        bannerActor = HEIN::UIComponent::FindActorByActionId(m_actorManager, actionId, bannerName ? bannerName : L"");
    }
    if (bannerActor)
    {
        bannerActor->SetVisible(true);
        bannerActor->SetActive(true);
        bannerID = bannerActor->GetID();
        if (auto* bannerComp = bannerActor->GetComponent<HEIN::UIComponent>())
        {
            bannerComp->SetVisible(true);
        }
        return;
    }

    bannerActor = m_actorManager.CreateActor(bannerName);
    bannerID = bannerActor->GetID();
    bannerActor->AddComponent<HEIN::TransformComponent>();
    auto* bannerComp = bannerActor->AddComponent<HEIN::UIComponent>();
    auto& elem = bannerComp->AddText(actionId, DirectX::SimpleMath::Vector2(284.634f, 171.203f), fallbackText, 1.26f);
    elem.layout.actionId = actionId;
    elem.layout.size = DirectX::SimpleMath::Vector2(710.0f, 129.0f);
    if (!defaultFontPath.empty())
    {
        elem.layout.fontPath = HEIN::StringUtils::ToString(defaultFontPath);
    }
    if (auto* txt = std::get_if<HEIN::UITextData>(&elem.data))
    {
        txt->color = fallbackColor;
        txt->shadowColor = DirectX::SimpleMath::Vector4(0.0f, 0.0f, 0.0f, fallbackColor.w * 0.85f);
        txt->drawShadow = true;
        txt->centered = false;
    }
    bannerActor->Start();
}

void GameScene::ActivateEndScreenButton(
    GameContext& /*gameContext*/,
    HEIN::ActorID& buttonID,
    const wchar_t* buttonName,
    const char* fallbackText,
    const DirectX::SimpleMath::Vector2& fallbackPos,
    const DirectX::SimpleMath::Vector2& fallbackSize,
    const std::wstring& defaultFontPath
)
{
    const std::string actionId = HEIN::StringUtils::ToString(buttonName ? std::wstring(buttonName) : std::wstring());
    HEIN::Actor* buttonActor = m_actorManager.GetActor(buttonID);
    if (!buttonActor)
    {
        buttonActor = HEIN::UIComponent::FindActorByActionId(m_actorManager, actionId, buttonName ? buttonName : L"");
    }
    if (buttonActor)
    {
        buttonActor->SetVisible(true);
        buttonActor->SetActive(true);
        buttonID = buttonActor->GetID();
        if (auto* buttonComp = buttonActor->GetComponent<HEIN::UIComponent>())
        {
            // Keep button hidden until the end-screen reveal debounce timer finishes
            buttonComp->SetVisible(false);
        }
        return;
    }

    buttonActor = m_actorManager.CreateActor(buttonName);
    buttonID = buttonActor->GetID();
    buttonActor->AddComponent<HEIN::TransformComponent>();
    auto* buttonComp = buttonActor->AddComponent<HEIN::UIComponent>();
    auto& elem = buttonComp->AddButton(actionId, fallbackPos, fallbackSize, fallbackText);
    elem.layout.actionId = actionId;
    if (!defaultFontPath.empty())
    {
        elem.layout.fontPath = HEIN::StringUtils::ToString(defaultFontPath);
    }
    if (auto* btn = std::get_if<HEIN::UIButtonData>(&elem.data))
    {
        btn->fontScale = 0.57f;
        btn->drawBackgroundBox = false;
        btn->useOrnamentalGlow = true;
        btn->drawDiamonds = true;
    }
    buttonComp->SetVisible(false);
    auto* btnSound = buttonActor->AddComponent<HEIN::SoundComponent>();
    btnSound->ApplyPreset("UIButton");
    buttonActor->Start();
}

void GameScene::UpdateEndScreenFlow(GameContext& gameContext, float deltaTime, float& timer, bool allowRetry)
{
    // Hold active player stationary while the Victory or GameOver overlay is presented
    if (HEIN::Actor* player = GetPlayerActor())
    {
        if (auto* bb = player->GetComponent<HEIN::CombatBlackBoard>())
        {
            bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->isAttacking = false;
            bb->isJumping = false;
            bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
        }
        if (auto* rb = player->GetComponent<HEIN::RigidBodyComponent>())
        {
            rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        }
    }

    timer += deltaTime;
    bool backToTitle = false;
    bool retryMatch = false;

    // Wait 2.0 seconds before revealing interactive buttons so combat clicks cannot skip the banner
    if (timer >= 2.0f)
    {
        if (allowRetry)
        {
            if (auto* retryActor = m_actorManager.GetActor(m_retryButtonID))
            {
                if (auto* retryComp = retryActor->GetComponent<HEIN::UIComponent>())
                {
                    retryComp->SetVisible(true);
                    if (retryComp->IsAnyButtonClicked())
                    {
                        retryMatch = true;
                    }
                }
            }
        }

        if (auto* btnActor = m_actorManager.GetActor(m_backToTitleButtonID))
        {
            if (auto* btnComp = btnActor->GetComponent<HEIN::UIComponent>())
            {
                btnComp->SetVisible(true);
                if (btnComp->IsAnyButtonClicked())
                {
                    backToTitle = true;
                }
            }
        }

        if (timer >= 25.0f)
        {
            backToTitle = true;
        }
    }

    if (retryMatch)
    {
        if (gameContext.sceneManager && !gameContext.sceneManager->IsTransitioning())
        {
            gameContext.sceneManager->LoadScene("GameScene");
        }
        else
        {
            ResetMatch(gameContext);
        }
        return;
    }

    if (backToTitle && gameContext.sceneManager && !gameContext.sceneManager->IsTransitioning())
    {
        gameContext.sceneManager->LoadScene("TitleScene");
    }
}

void GameScene::SetPauseMenuOpen(bool open, GameContext& gameContext)
{
    m_isPauseMenuOpen = open;
    const std::wstring defaultFont = ResolveEndScreenFontPath();

    if (open)
    {
        ActivateEndScreenBanner(
            gameContext,
            m_pauseBannerID,
            L"PauseBanner",
            "P A U S E D",
            DirectX::SimpleMath::Vector4(0.95f, 0.88f, 0.65f, 1.0f),
            defaultFont
        );
        ActivateEndScreenButton(
            gameContext,
            m_resumeButtonID,
            L"ResumeButton",
            "RESUME",
            DirectX::SimpleMath::Vector2(514.2f, 324.0f),
            DirectX::SimpleMath::Vector2(280.0f, 50.0f),
            defaultFont
        );
        ActivateEndScreenButton(
            gameContext,
            m_backToTitleButtonID,
            L"BackToTitleButton",
            "BACK TO TITLE",
            DirectX::SimpleMath::Vector2(514.2f, 396.0f),
            DirectX::SimpleMath::Vector2(280.0f, 50.0f),
            defaultFont
        );
        if (auto* resumeAct = m_actorManager.GetActor(m_resumeButtonID))
        {
            if (auto* btn = resumeAct->GetComponent<HEIN::UIComponent>()) btn->SetVisible(true);
        }
        if (auto* backAct = m_actorManager.GetActor(m_backToTitleButtonID))
        {
            if (auto* btn = backAct->GetComponent<HEIN::UIComponent>()) btn->SetVisible(true);
        }
        m_actorManager.InvalidateComponentCache();
    }
    else
    {
        if (auto* pauseAct = m_actorManager.GetActor(m_pauseBannerID))
        {
            pauseAct->SetVisible(false);
            pauseAct->SetActive(false);
        }
        if (auto* resumeAct = m_actorManager.GetActor(m_resumeButtonID))
        {
            resumeAct->SetVisible(false);
            resumeAct->SetActive(false);
        }
        if (!IsMatchEnded())
        {
            if (auto* backAct = m_actorManager.GetActor(m_backToTitleButtonID))
            {
                backAct->SetVisible(false);
                backAct->SetActive(false);
            }
        }
        m_actorManager.InvalidateComponentCache();
    }
}

void GameScene::UpdatePauseMenu(GameContext& gameContext)
{
    bool shouldResume = false;
    bool shouldReturnTitle = false;

    if (auto* resumeAct = m_actorManager.GetActor(m_resumeButtonID))
    {
        if (auto* btn = resumeAct->GetComponent<HEIN::UIComponent>())
        {
            btn->SetVisible(true);
            btn->Update(m_rawDeltaTime);
            if (btn->IsAnyButtonClicked()) shouldResume = true;
        }
    }
    if (auto* backAct = m_actorManager.GetActor(m_backToTitleButtonID))
    {
        if (auto* btn = backAct->GetComponent<HEIN::UIComponent>())
        {
            btn->SetVisible(true);
            btn->Update(m_rawDeltaTime);
            if (btn->IsAnyButtonClicked()) shouldReturnTitle = true;
        }
    }

    if (shouldResume)
    {
        SetPauseMenuOpen(false, gameContext);
        return;
    }
    if (shouldReturnTitle)
    {
        SetPauseMenuOpen(false, gameContext);
        if (gameContext.sceneManager && !gameContext.sceneManager->IsTransitioning())
        {
            gameContext.sceneManager->LoadScene("TitleScene");
        }
    }
}

void GameScene::RespawnPlayerInScene(GameContext& gameContext)
{
    m_isGameOver = false;
    m_gameOverTimer = 0.0f;
    m_flowState = GameFlowState::Gameplay;

    // Capture in-flight Soul Sling actor IDs before clearing transition state so mid-air Souls are never stranded.
    const HEIN::SlingshotVisualState prevSling = m_possessionSystem.GetVisualState();
    const HEIN::ActorID flightSoulID = prevSling.soulActorID;
    const HEIN::ActorID sourceVesselID = prevSling.sourceVesselID;
    const bool wasInGhostMode = m_possessionSystem.IsGhost();

    m_possessionSystem.ClearTransitionState();
    m_postProcessSystem.ClearRuntimeOverride();

    HEIN::Actor* activePlayer = GetPlayerActor();
    if (!activePlayer && sourceVesselID != HEIN::INVALID_ACTOR_ID)
    {
        activePlayer = m_actorManager.GetActor(sourceVesselID);
    }
    const bool respawnAsGhost = (activePlayer != nullptr) && (wasInGhostMode || IsActorGhostMode(activePlayer));
    m_possessionSystem.SetGhostState(respawnAsGhost);

    // Clean up any separate flying Soul actor (e.g. intercepted mid-air during a vessel swap) so it never freezes in mid-air.
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* actor = pair.second.get();
        if (!actor || actor == activePlayer) continue;
        const bool isSeparateSoul = (actor->GetID() == flightSoulID) || (actor->GetActorType() == HEIN::ActorType::Ghost);
        if (!isSeparateSoul) continue;

        actor->SetActive(false);
        actor->SetVisible(false);
        actor->TriggerHitstopFrames(0);
        if (auto* model = actor->GetComponent<HEIN::SkinnedModelComponent>())
        {
            model->SetVisible(false);
        }
        if (auto* faction = actor->GetComponent<HEIN::FactionComponent>())
        {
            faction->SetTargetable(false);
            faction->SetLockedOn(false);
            faction->SetTargetID(HEIN::INVALID_ACTOR_ID);
        }
        if (auto* health = actor->GetComponent<HEIN::HealthComponent>())
        {
            health->SetCurrentHealth((std::max)(1.0f, health->GetMaxHealth()));
            health->SetInvincible(false);
            health->SetGameplayInvincible(false);
        }
        if (auto* tr = actor->GetComponent<HEIN::TransformComponent>())
        {
            const DirectX::SimpleMath::Vector3 euler = tr->GetRotationEuler();
            tr->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, euler.y, 0.0f));
        }
        if (auto* rb = actor->GetComponent<HEIN::RigidBodyComponent>())
        {
            rb->SetKinematic(false);
            rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        }
        if (auto* animator = actor->GetComponent<HEIN::AnimatorComponent>())
        {
            if (animator->GetPoseSourceType() == HEIN::PoseSourceType::MotionMatching)
            {
                animator->SetLocomotionDriven(true);
            }
        }
    }

    // Restore full health, stamina, mana, and combat state on all player-side vessels and the active player.
    for (const auto& pair : m_actorManager.GetAllActors())
    {
        HEIN::Actor* actor = pair.second.get();
        if (!actor) continue;
        const bool isRespawnTarget = (actor == activePlayer) || (actor->GetComponent<HEIN::PossessableComponent>() != nullptr);
        if (!isRespawnTarget) continue;

        if (auto* health = actor->GetComponent<HEIN::HealthComponent>())
        {
            const float targetHp = IsActorGhostMode(actor) ? 1.0f : (std::max)(1.0f, health->GetMaxHealth());
            health->SetCurrentHealth(targetHp);
            health->SetInvincible(false);
            health->SetGameplayInvincible(actor != activePlayer);
        }
        if (auto* bb = actor->GetComponent<HEIN::CombatBlackBoard>())
        {
            bb->currentStamina = bb->maxStamina;
            bb->currentMana = bb->maxMana;
            bb->staminaRegenTimer = 0.0f;
            bb->manaRegenTimer = 0.0f;
            bb->dodgeCooldownTimer = 0.0f;
            bb->blockCooldownTimer = 0.0f;
            bb->consecutiveHitsTaken = 0;
            bb->isAttacking = false;
            bb->isJumping = false;
            bb->isSprinting = false;
            bb->isSprintExhausted = false;
            bb->isBlockBroken = false;
            bb->currentStance = HEIN::CombatStance::Idle;
            bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->localMoveIntent = DirectX::SimpleMath::Vector3::Zero;
            bb->currentVelocity = DirectX::SimpleMath::Vector3::Zero;
        }
        if (auto* rb = actor->GetComponent<HEIN::RigidBodyComponent>())
        {
            rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
        }
        if (auto* cm = actor->GetComponent<HEIN::CharacterMovementComponent>())
        {
            cm->ClearImpulse();
        }
    }

    if (activePlayer != nullptr)
    {
        m_playerID = activePlayer->GetID();
        gameContext.activeViewerActorID = m_playerID;

        activePlayer->SetActive(true);
        activePlayer->SetVisible(true);
        activePlayer->TriggerHitstopFrames(0);

        // Respawn the active actor at its own authored floor spawn position (avoiding overlapping other vessels).
        DirectX::SimpleMath::Vector3 respawnPos = m_initialPlayerSpawnPos;
        bool hasRespawnPos = m_hasInitialPlayerSpawnPos;
        if (auto it = m_initialActorSpawnPositions.find(activePlayer->GetID()); it != m_initialActorSpawnPositions.end())
        {
            respawnPos = it->second;
            hasRespawnPos = true;
        }
        if (auto* tr = activePlayer->GetComponent<HEIN::TransformComponent>())
        {
            if (hasRespawnPos)
            {
                tr->SetPosition(respawnPos + DirectX::SimpleMath::Vector3(0.0f, 0.5f, 0.0f));
            }
            const DirectX::SimpleMath::Vector3 euler = tr->GetRotationEuler();
            tr->SetRotationEuler(DirectX::SimpleMath::Vector3(0.0f, euler.y, 0.0f));
        }

        if (respawnAsGhost)
        {
            // Restore grounded playable Soul state (clears kinematic mid-air flight, pitch lean, and locked flight pose).
            if (auto* model = activePlayer->GetComponent<HEIN::SkinnedModelComponent>())
            {
                model->SetVisible(true);
                model->SetGhostMode(true);
            }
            if (auto* faction = activePlayer->GetComponent<HEIN::FactionComponent>())
            {
                faction->SetFactionMask(1u);
                faction->SetHostileMask(0u);
                faction->SetTargetable(true);
                faction->SetLockedOn(false);
                faction->SetTargetID(HEIN::INVALID_ACTOR_ID);
            }
            if (auto* health = activePlayer->GetComponent<HEIN::HealthComponent>())
            {
                health->SetMaxHealth(1.0f);
                health->SetCurrentHealth(1.0f);
                health->SetInvincible(false);
                health->SetGameplayInvincible(false);
            }
            if (auto* input = activePlayer->GetComponent<HEIN::PlayerInputComponent>())
            {
                input->SetInputEnabled(true);
            }
            if (auto* move = activePlayer->GetComponent<HEIN::CharacterMovementComponent>())
            {
                move->SetMovementEnabled(true);
                move->SetAutoCrossfadeLocomotion(true);
                move->SetAllowLockOnFacing(false);
                move->ClearImpulse();
            }
            if (auto* rb = activePlayer->GetComponent<HEIN::RigidBodyComponent>())
            {
                rb->SetKinematic(false);
                rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
                rb->SetNeedsInitialSnap(true);
            }
            if (auto* col = activePlayer->GetComponent<HEIN::CapsuleColliderComponent>())
            {
                col->SetEnabled(true);
                col->SetTrigger(false);
            }
            if (auto* animator = activePlayer->GetComponent<HEIN::AnimatorComponent>())
            {
                if (animator->GetPoseSourceType() == HEIN::PoseSourceType::MotionMatching)
                {
                    animator->SetLocomotionDriven(true);
                }
                else if (animator->HasAnimation("Anim0"))
                {
                    animator->ChangeAnimation("Anim0");
                }
                else if (animator->HasAnimation("Idle"))
                {
                    animator->ChangeAnimation("Idle");
                }
            }
            if (auto* sm = activePlayer->GetComponent<HEIN::CombatStateMachineComponent>())
            {
                sm->SetSimulationEnabled(false);
            }
        }
        else
        {
            // Re-possess the active vessel so any mid-sling ReleaseVessel dormancy (kinematic/no-input) is fully reversed.
            HEIN::ActorFactory::PossessVessel(activePlayer, m_actorManager, &gameContext);
            m_possessionSystem.RegisterVessel(activePlayer);
            if (auto* rb = activePlayer->GetComponent<HEIN::RigidBodyComponent>())
            {
                rb->SetKinematic(false);
                rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
                rb->SetNeedsInitialSnap(true);
            }
            if (auto* sm = activePlayer->GetComponent<HEIN::CombatStateMachineComponent>())
            {
                sm->SetSimulationEnabled(true);
                if (sm->HasState("Idle"))
                {
                    sm->ChangeState("Idle", 0.05f);
                    sm->ApplyPendingState();
                }
            }
        }

        // Retarget all active hostile AI cleanly back to the respawned player actor.
        for (HEIN::BehaviourTreeComponent* bt : m_actorManager.GetActiveComponents<HEIN::BehaviourTreeComponent>())
        {
            if (bt)
            {
                bt->SetTargetID(activePlayer->GetID());
            }
        }

        if (auto* camera = GetActiveCameraController(gameContext))
        {
            SetupCameraModes(gameContext, camera, activePlayer->GetComponent<HEIN::SkinnedModelComponent>());
            camera->RequestSwitch(HEIN::CameraType::Spring);
            camera->ApplyRequest();
            if (auto* spring = dynamic_cast<HEIN::SpringCameraMode*>(camera->GetCurrentCameraMode()))
            {
                spring->RecenterBehindActor();
            }
        }
    }

    m_postProcessSystem.TriggerGlobalImpactPulse(0.012f, 0.08f, 0.28f, 0.25f);
    m_actorManager.InvalidateComponentCache();
}

void GameScene::TriggerVictory(GameContext& gameContext)
{
    if (m_isVictory) return;
    m_isVictory = true;
    m_victoryTimer = 0.0f;

    PrepareEndScreenActorAndCamera(gameContext);

    // Delete the boss actor upon defeat as requested
    if (HEIN::Actor* enemy = GetEnemyActor())
    {
        m_actorManager.DestroyID(enemy->GetID());
    }
    if (m_enemyID != HEIN::INVALID_ACTOR_ID)
    {
        m_actorManager.DestroyID(m_enemyID);
    }
    m_enemyID = HEIN::INVALID_ACTOR_ID;

    const std::wstring defaultFontPath = ResolveEndScreenFontPath();
    ActivateEndScreenBanner(
        gameContext,
        m_victoryBannerID,
        L"VictoryBanner",
        "Y O U   W I N",
        DirectX::SimpleMath::Vector4(0.98f, 0.86f, 0.38f, 1.0f),
        defaultFontPath
    );
    ActivateEndScreenButton(
        gameContext,
        m_backToTitleButtonID,
        L"BackToTitleButton",
        "BACK TO TITLE",
        DirectX::SimpleMath::Vector2(514.2f, 336.186f),
        DirectX::SimpleMath::Vector2(280.0f, 50.0f),
        defaultFontPath
    );
}

HEIN::EncounterTriggerComponent* GameScene::GetActiveEncounterComponent()
{
    if (m_activeEncounterActorID != HEIN::INVALID_ACTOR_ID)
    {
        if (auto* actor = m_actorManager.GetActor(m_activeEncounterActorID))
        {
            if (auto* enc = actor->GetComponent<HEIN::EncounterTriggerComponent>())
            {
                return enc;
            }
        }
    }

    for (const auto& [id, actor] : m_actorManager.GetAllActors())
    {
        if (!actor || !actor->IsActive()) continue;
        if (auto* enc = actor->GetComponent<HEIN::EncounterTriggerComponent>())
        {
            if (enc->IsPlayingCutscene())
            {
                m_activeEncounterActorID = id;
                return enc;
            }
        }
    }

    return nullptr;
}

HEIN::GameFlowStateMachineComponent* GameScene::GetGameFlowComponent()
{
    if (m_gameManagerID != HEIN::INVALID_ACTOR_ID)
    {
        if (auto* actor = m_actorManager.GetActor(m_gameManagerID))
        {
            return actor->GetComponent<HEIN::GameFlowStateMachineComponent>();
        }
    }
    if (auto* actor = m_actorManager.GetActorByName(L"GameManager"))
    {
        m_gameManagerID = actor->GetID();
        return actor->GetComponent<HEIN::GameFlowStateMachineComponent>();
    }
    return nullptr;
}
void GameScene::ChangeFlowState(GameFlowState newState, GameContext& gameContext)
{
    if (m_flowState == newState) return;
    m_flowState = newState;
    m_flowTimer = 0.0f;
    if (auto* flowComp = GetGameFlowComponent())
    {
        flowComp->ChangeState(newState, gameContext);
    }
    switch (m_flowState)
    {
    case GameFlowState::Intro:
        m_hasPlayedIntro = true;
        if (auto* flowComp = GetGameFlowComponent())
        {
            flowComp->SetHasPlayedIntro(true);
            flowComp->FreezeBossAndPlayer(gameContext);
        }
        else
        {
            if (auto* enemy = GetEnemyActor())
            {
                if (auto* bt = enemy->GetComponent<HEIN::BehaviourTreeComponent>())
                {
                    bt->SetPaused(true);
                }
                if (auto* bb = enemy->GetComponent<HEIN::CombatBlackBoard>())
                {
                    bb->moveIntent = DirectX::SimpleMath::Vector3::Zero;
                    bb->isAttacking = false;
                    bb->activeNodeName = "Cinematic (Paused)";
                }
                if (auto* faction = enemy->GetComponent<HEIN::FactionComponent>())
                {
                    faction->SetLockedOn(false);
                }
                if (auto* rb = enemy->GetComponent<HEIN::RigidBodyComponent>())
                {
                    rb->SetVelocity(DirectX::SimpleMath::Vector3::Zero);
                }
                if (auto* cm = enemy->GetComponent<HEIN::CharacterMovementComponent>())
                {
                    cm->ClearImpulse();
                }
                if (auto* combat = enemy->GetComponent<HEIN::CombatStateMachineComponent>())
                {
                    if (combat->GetCurrentStateName() != "Idle")
                    {
                        combat->ChangeState("Idle", 0.1f);
                    }
                }
                if (auto* animator = enemy->GetComponent<HEIN::AnimatorComponent>())
                {
                    if (animator->HasAnimation("Idle"))
                    {
                        animator->ChangeAnimation("Idle");
                    }
                }
            }
        }
        if (auto* camera = GetActiveCameraController(gameContext))
        {
            camera->RequestSwitch(HEIN::CameraType::Cinematic);
            camera->ApplyRequest();
            if (auto* cinematic = dynamic_cast<HEIN::CinematicMode*>(camera->GetCurrentCameraMode()))
            {
                cinematic->Play();
            }
        }
        break;

    case GameFlowState::Gameplay:
        if (auto* enc = GetActiveEncounterComponent())
        {
            // The encounter component manages delayed AI wake-up and unfreezing once camera blend completes
        }
        else if (auto* flowComp = GetGameFlowComponent())
        {
            flowComp->UnfreezeBossAndPlayer(gameContext);
        }
        else
        {
            if (auto* enemy = GetEnemyActor())
            {
                if (auto* bt = enemy->GetComponent<HEIN::BehaviourTreeComponent>())
                {
                    bt->SetPaused(false);
                }
                if (auto* animator = enemy->GetComponent<HEIN::AnimatorComponent>())
                {
                    if (animator->HasAnimation("Idle"))
                    {
                        animator->ChangeAnimation("Idle");
                    }
                }
            }
        }

        if (auto* camera = GetActiveCameraController(gameContext))
        {
            auto* player = GetPlayerActor();
            const bool isGhostPlayer = (m_possessionSystem.IsGhost() || IsActorGhostMode(player));
            auto* activeEnc = GetActiveEncounterComponent();
            const bool lockOnEnd = (activeEnc != nullptr && activeEnc->IsLockOnOnEndEnabled());
            if (lockOnEnd && !isGhostPlayer && m_activeEncounterActorID != HEIN::INVALID_ACTOR_ID && m_actorManager.GetActor(m_activeEncounterActorID) != nullptr)
            {
                if (camera->GetCurrentCameraType() != HEIN::CameraType::LockOn)
                {
                    camera->RequestSwitch(HEIN::CameraType::LockOn);
                    camera->ApplyRequest();
                }
                if (auto* lockOn = dynamic_cast<HEIN::LockOnCameraMode*>(camera->GetCurrentCameraMode()))
                {
                    lockOn->SetTargetID(m_activeEncounterActorID);
                }
            }
            else if (camera->GetCurrentCameraType() != HEIN::CameraType::LockOn || isGhostPlayer)
            {
                if (camera->GetCurrentCameraType() != HEIN::CameraType::Spring)
                {
                    camera->RequestSwitch(HEIN::CameraType::Spring);
                    camera->ApplyRequest();
                }
                if (auto* springCam = dynamic_cast<HEIN::SpringCameraMode*>(camera->GetCurrentCameraMode()))
                {
                    springCam->RecenterBehindActor();
                }
            }
            camera->UpdateMouseMode();
        }

        break;
    case GameFlowState::Victory:
        TriggerVictory(gameContext);
        break;
    case GameFlowState::GameOver:
        TriggerGameOver(gameContext);
        break;
    }
}
void GameScene::TriggerGameOver(GameContext& gameContext)
{
    if (m_isGameOver) return;
    m_isGameOver = true;
    m_gameOverTimer = 0.0f;

    // End any active intercept slow-motion or Soul Realm post-process tint before showing GameOver UI
    m_possessionSystem.ClearTransitionState();
    m_postProcessSystem.ClearRuntimeOverride();
    PrepareEndScreenActorAndCamera(gameContext);

    const std::wstring defaultFontPath = ResolveEndScreenFontPath();
    ActivateEndScreenBanner(
        gameContext,
        m_gameOverBannerID,
        L"GameOverBanner",
        "Y O U   D I E D",
        DirectX::SimpleMath::Vector4(0.85f, 0.12f, 0.12f, 1.0f),
        defaultFontPath
    );
    ActivateEndScreenButton(
        gameContext,
        m_backToTitleButtonID,
        L"BackToTitleButton",
        "BACK TO TITLE",
        DirectX::SimpleMath::Vector2(514.2f, 336.186f),
        DirectX::SimpleMath::Vector2(280.0f, 50.0f),
        defaultFontPath
    );
    ActivateEndScreenButton(
        gameContext,
        m_retryButtonID,
        L"RetryButton",
        "RETRY",
        DirectX::SimpleMath::Vector2(514.2f, 406.0f),
        DirectX::SimpleMath::Vector2(280.0f, 50.0f),
        defaultFontPath
    );
}
void GameScene::ResetMatch(GameContext& gameContext)
{
    m_isPauseMenuOpen = false;
    // Hide pause, victory, and game over UI elements without destroying user-created scene actors
    if (auto* pauseAct = m_actorManager.GetActor(m_pauseBannerID)) { pauseAct->SetVisible(false); pauseAct->SetActive(false); }
    else if (auto* pAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "PauseBanner", L"PauseBanner")) { pAct->SetVisible(false); pAct->SetActive(false); }
    if (auto* resumeAct = m_actorManager.GetActor(m_resumeButtonID)) { resumeAct->SetVisible(false); resumeAct->SetActive(false); }
    else if (auto* resAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "ResumeButton", L"ResumeButton")) { resAct->SetVisible(false); resAct->SetActive(false); }
    if (auto* victoryAct = m_actorManager.GetActor(m_victoryBannerID)) { victoryAct->SetVisible(false); victoryAct->SetActive(false); }
    else if (auto* vAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "VictoryBanner", L"VictoryBanner")) { vAct->SetVisible(false); vAct->SetActive(false); }
    if (auto* gameOverAct = m_actorManager.GetActor(m_gameOverBannerID)) { gameOverAct->SetVisible(false); gameOverAct->SetActive(false); }
    else if (auto* goAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "GameOverBanner", L"GameOverBanner")) { goAct->SetVisible(false); goAct->SetActive(false); }
    if (auto* retryAct = m_actorManager.GetActor(m_retryButtonID)) { retryAct->SetVisible(false); retryAct->SetActive(false); }
    else if (auto* rAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "RetryButton", L"RetryButton")) { rAct->SetVisible(false); rAct->SetActive(false); }
    if (auto* backBtn = m_actorManager.GetActor(m_backToTitleButtonID)) { backBtn->SetVisible(false); backBtn->SetActive(false); }
    else if (auto* bAct = HEIN::UIComponent::FindActorByActionId(m_actorManager, "BackToTitleButton", L"BackToTitleButton")) { bAct->SetVisible(false); bAct->SetActive(false); }
    m_possessionSystem.RefreshPossessPromptActor(m_actorManager, m_isPlaying);

    // Ensure a data-bound "Ability.SoulSling" IconSlot exists on the scene HUD canvas (auto-upgrades legacy unbound slots).
    bool hasSoulSlingSlot = false;
    for (HEIN::UIComponent* uiComp : m_actorManager.GetActiveComponents<HEIN::UIComponent>())
    {
        if (!uiComp) continue;
        for (HEIN::UIElement& elem : uiComp->GetElements())
        {
            if (auto* icon = std::get_if<HEIN::UIIconData>(&elem.data))
            {
                if (icon->bindingKey == "Ability.SoulSling")
                {
                    hasSoulSlingSlot = true;
                    break;
                }
                if (elem.layout.id == "SoulSling")
                {
                    icon->bindingKey = "Ability.SoulSling";
                    hasSoulSlingSlot = true;
                    break;
                }
            }
        }
        if (hasSoulSlingSlot) break;
    }
    if (!hasSoulSlingSlot)
    {
        HEIN::Actor* hudHost = m_actorManager.GetActor(m_gameManagerID);
        if (!hudHost) hudHost = m_actorManager.GetActorByName(L"GameManager");
        if (hudHost)
        {
            auto* uiComp = hudHost->GetComponent<HEIN::UIComponent>();
            if (!uiComp) uiComp = hudHost->AddComponent<HEIN::UIComponent>();
            if (uiComp)
            {
                uiComp->AddIconSlot("SoulSling", { 48.0f, 588.0f }, { 68.0f, 68.0f }, "Q", "", "Ability.SoulSling");
            }
            m_actorManager.InvalidateComponentCache();
        }
    }

    // Ensure a ContextualHintComponent exists on GameManager so non-blocking Soul-Whisper prompts work out of the box.
    bool hasContextualHint = false;
    for (HEIN::ContextualHintComponent* hintComp : m_actorManager.GetActiveComponents<HEIN::ContextualHintComponent>())
    {
        if (hintComp)
        {
            hintComp->ResetProgress();
            hasContextualHint = true;
        }
    }
    if (!hasContextualHint)
    {
        HEIN::Actor* hudHost = m_actorManager.GetActor(m_gameManagerID);
        if (!hudHost) hudHost = m_actorManager.GetActorByName(L"GameManager");
        if (hudHost)
        {
            if (auto* hintComp = hudHost->AddComponent<HEIN::ContextualHintComponent>())
            {
                hintComp->Start();
            }
            m_actorManager.InvalidateComponentCache();
        }
    }
    m_isVictory = false;
    m_victoryTimer = 0.0f;
    m_isGameOver = false;
    m_gameOverTimer = 0.0f;
    m_postProcessSystem.ClearRuntimeOverride();
    m_possessionSystem.ClearTransitionState();
    // Reset actors and re-link post scene load

    if (auto* audio = HEIN::AudioSystem::GetInstance())
    {
        audio->ResetAllDucking();
        audio->StopBGM(0.35f);
    }

    PostSceneLoadInit(gameContext);

    // - Reset all encounter components in scene
    for (const auto& [id, actor] : m_actorManager.GetAllActors())
    {
        if (!actor) continue;
        if (auto* enc = actor->GetComponent<HEIN::EncounterTriggerComponent>())
        {
            enc->ResetEncounter();
        }
    }
    m_activeEncounterActorID = HEIN::INVALID_ACTOR_ID;

    ChangeFlowState(GameFlowState::Gameplay, gameContext);
    if (HEIN::CameraController* camera = GetActiveCameraController(gameContext))
    {
        if (camera->GetSavedCameraType().has_value())
        {
            camera->RequestSwitch(*camera->GetSavedCameraType());
            camera->ApplyRequest();
        }
        camera->UpdateMouseMode();
    }
}
} // namespace HEIN
