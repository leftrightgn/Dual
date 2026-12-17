#pragma once
#include "../../External/Engine/Components/IComponent.h"
#include "../../External/Engine/Common/EngineTypes.h"
#include <string>

namespace HEIN
{
	/**
	 * @class TitleMenuControllerComponent
	 * @brief Data-driven gameplay component for title/menu screens: plays intro BGM on enter
	 * and routes the Start button conditionally based on tutorial completion profile.
	 */
	class TitleMenuControllerComponent : public IComponent
	{
	public:
		explicit TitleMenuControllerComponent(Actor* owner);
		~TitleMenuControllerComponent() override = default;

		void Start() override;
		void Update(float deltaTime) override;
		std::string GetComponentName() const override { return "TitleMenuControllerComponent"; }
		nlohmann::json Serialize() override;
		void Deserialize(const nlohmann::json& data) override;
		void OnInspectorGUI(GameContext& gameContext) override;

	private:
		std::string m_startActionId = "StartGame";
		std::string m_defaultPlayScene = "GameScene";
		std::string m_tutorialScene = "TutorialScene";
		bool m_checkTutorialProfile = true;
		std::string m_bgmCueName = "BGM_Intro";
		float m_bgmVolumeMultiplier = 0.65f;
		bool m_allowDebugEscapeQuit = true;

		ActorID m_cachedStartActorID = INVALID_ACTOR_ID;
		bool m_hasStartedBgm = false;
	};
}
