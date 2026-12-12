#include "pch.h"
#include "PlayerProfile.h"
#include "Scene/SceneFileHelper.h"
#include "../../External/Engine/Common/json.hpp"

namespace HEIN
{
	static constexpr const char* kProfileFileName = "PlayerProfile.json";
	static constexpr const char* kProfileRelativePath = "Resources/Data/PlayerProfile.json";

	bool PlayerProfile::HasCompletedTutorial()
	{
		nlohmann::json data;
		if (!SceneFileHelper::LoadJSONFromCandidates({ kProfileRelativePath }, data))
		{
			return false;
		}
		return data.value("hasCompletedTutorial", false);
	}

	void PlayerProfile::SetTutorialCompleted(bool completed)
	{
		nlohmann::json data;
		SceneFileHelper::LoadJSONFromCandidates({ kProfileRelativePath }, data);
		if (!data.is_object())
		{
			data = nlohmann::json::object();
		}
		data["hasCompletedTutorial"] = completed;
		SceneFileHelper::WriteTextToPaths(
			data.dump(4),
			{ SceneFileHelper::ResolveDataWritePath(kProfileFileName) }
		);
	}
}
