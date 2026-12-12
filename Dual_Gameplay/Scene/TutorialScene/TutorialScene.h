#pragma once
#include "../GameScene/GameScene.h"

namespace HEIN
{
	// Free-roam Street Fighter 6 White-Space training scene reusing the full GameScene combat runtime.
	class TutorialScene : public GameScene
	{
	public:
		TutorialScene()
			: GameScene(MakeTutorialConfig())
		{
		}

	private:
		static GameSceneConfig MakeTutorialConfig()
		{
			GameSceneConfig cfg;
			cfg.sceneFileName = "TutorialScene.json";
			cfg.sceneRelativePath = "Resources/Data/TutorialScene.json";
			cfg.skyboxTexturePath = L"Resources/Textures/whitespace_skybox.dds";
			cfg.triggerVictoryWhenAllHostilesDie = false;
			return cfg;
		}
	};
}
