#include "pch.h"
#include "TitleMenuControllerComponent.h"
#include "Common/PlayerProfile.h"
#include "../../External/Engine/Common/InputManager.h"
#include "../../External/Engine/Components/SoundComponent.h"
#include "../../External/Engine/Components/UIComponent.h"
#include "../../External/Engine/Entities/Actor.h"
#include "../../External/Engine/Entities/ActorManager.h"
#include "../../External/Engine/Framework/GameContext.h"
#include "../../External/Engine/Scene/SceneManager.h"
#include <Windows.h>
#include <cstdio>
#if HEIN_WITH_EDITOR
#include "../../External/Engine/ImGui/imgui.h"
#endif

namespace HEIN
{
	TitleMenuControllerComponent::TitleMenuControllerComponent(Actor* owner)
		: IComponent(owner)
	{
	}

	void TitleMenuControllerComponent::Start()
	{
		m_cachedStartActorID = INVALID_ACTOR_ID;
		m_hasStartedBgm = false;
	}

	void TitleMenuControllerComponent::Update(float /*deltaTime*/)
	{
		GameContext* gameContext = GetGameContext();
		if (!gameContext || gameContext->isEditorMode || !gameContext->actorManager) return;
		ActorManager& actorManager = *gameContext->actorManager;

		// Trigger intro BGM cue once when Play Mode begins.
		if (!m_hasStartedBgm && !m_bgmCueName.empty())
		{
			for (const auto& pair : actorManager.GetAllActors())
			{
				Actor* actor = pair.second.get();
				if (!actor || !actor->IsActive()) continue;
				if (SoundComponent* sound = actor->GetComponent<SoundComponent>())
				{
					if (sound->HasCue(m_bgmCueName))
					{
						sound->PlayCue(m_bgmCueName, m_bgmVolumeMultiplier);
						m_hasStartedBgm = true;
						break;
					}
				}
			}
		}

		if (!gameContext->showUI) return;

		const bool isTransitioning = (gameContext->sceneManager && gameContext->sceneManager->IsTransitioning());
		if (!isTransitioning && gameContext->sceneManager && !m_startActionId.empty())
		{
			Actor* startActor = (m_cachedStartActorID != INVALID_ACTOR_ID)
				? actorManager.GetActor(m_cachedStartActorID)
				: nullptr;
			if (!startActor)
			{
				startActor = UIComponent::FindActorByActionId(actorManager, m_startActionId, L"StartButton");
				if (startActor)
				{
					m_cachedStartActorID = startActor->GetID();
				}
			}
			if (startActor)
			{
				if (UIComponent* startUi = startActor->GetComponent<UIComponent>())
				{
					if (startUi->IsAnyButtonClicked())
					{
						const std::string targetScene = (m_checkTutorialProfile && !PlayerProfile::HasCompletedTutorial())
							? m_tutorialScene
							: m_defaultPlayScene;
						if (!targetScene.empty())
						{
							gameContext->sceneManager->LoadScene(targetScene);
						}
					}
				}
			}
		}

#ifdef _DEBUG
		if (m_allowDebugEscapeQuit && InputManager::WasActionPressed(*gameContext, InputAction::Escape))
		{
			if (gameContext->isEditorApplication)
			{
				gameContext->requestStopPlay = true;
			}
			else
			{
				PostQuitMessage(0);
			}
		}
#endif
	}

	nlohmann::json TitleMenuControllerComponent::Serialize()
	{
		nlohmann::json data = IComponent::Serialize();
		data["StartActionId"] = m_startActionId;
		data["DefaultPlayScene"] = m_defaultPlayScene;
		data["TutorialScene"] = m_tutorialScene;
		data["CheckTutorialProfile"] = m_checkTutorialProfile;
		data["BgmCueName"] = m_bgmCueName;
		data["BgmVolumeMultiplier"] = m_bgmVolumeMultiplier;
		data["AllowDebugEscapeQuit"] = m_allowDebugEscapeQuit;
		return data;
	}

	void TitleMenuControllerComponent::Deserialize(const nlohmann::json& data)
	{
		IComponent::Deserialize(data);
		if (data.contains("StartActionId") && data["StartActionId"].is_string()) m_startActionId = data["StartActionId"].get<std::string>();
		if (data.contains("DefaultPlayScene") && data["DefaultPlayScene"].is_string()) m_defaultPlayScene = data["DefaultPlayScene"].get<std::string>();
		if (data.contains("TutorialScene") && data["TutorialScene"].is_string()) m_tutorialScene = data["TutorialScene"].get<std::string>();
		if (data.contains("CheckTutorialProfile")) m_checkTutorialProfile = data["CheckTutorialProfile"].get<bool>();
		if (data.contains("BgmCueName") && data["BgmCueName"].is_string()) m_bgmCueName = data["BgmCueName"].get<std::string>();
		if (data.contains("BgmVolumeMultiplier")) m_bgmVolumeMultiplier = data["BgmVolumeMultiplier"].get<float>();
		if (data.contains("AllowDebugEscapeQuit")) m_allowDebugEscapeQuit = data["AllowDebugEscapeQuit"].get<bool>();
	}

	void TitleMenuControllerComponent::OnInspectorGUI(GameContext& /*gameContext*/)
	{
#if HEIN_WITH_EDITOR
		if (!ImGui::CollapsingHeader("Title Menu Controller", ImGuiTreeNodeFlags_DefaultOpen)) return;
		char buf[128] = {};
		std::snprintf(buf, sizeof(buf), "%s", m_startActionId.c_str());
		if (ImGui::InputText("Start Action ID", buf, sizeof(buf))) m_startActionId = buf;
		std::snprintf(buf, sizeof(buf), "%s", m_defaultPlayScene.c_str());
		if (ImGui::InputText("Default Play Scene", buf, sizeof(buf))) m_defaultPlayScene = buf;
		std::snprintf(buf, sizeof(buf), "%s", m_tutorialScene.c_str());
		if (ImGui::InputText("Tutorial Scene", buf, sizeof(buf))) m_tutorialScene = buf;
		ImGui::Checkbox("Route First-Time Players to Tutorial", &m_checkTutorialProfile);
		std::snprintf(buf, sizeof(buf), "%s", m_bgmCueName.c_str());
		if (ImGui::InputText("Intro BGM Cue", buf, sizeof(buf))) m_bgmCueName = buf;
		ImGui::SliderFloat("BGM Volume Scale", &m_bgmVolumeMultiplier, 0.0f, 1.5f);
		ImGui::Checkbox("Debug Escape Quits", &m_allowDebugEscapeQuit);
#endif
	}
}
