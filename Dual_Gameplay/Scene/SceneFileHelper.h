#pragma once

#include "../../External/Engine/Common/json.hpp"
#include <Windows.h>
#include <string>
#include <vector>

namespace HEIN
{
	/**
	 * @class SceneFileHelper
	 * @brief Shared scene JSON path resolution, candidate loading, and Win32 Open/Save dialogs.
	 */
	class SceneFileHelper
	{
	public:
		static std::string ResolveDataWritePath(const std::string& filenameUnderResourcesData);
		static bool LoadJSONFromCandidates(
			const std::vector<std::string>& candidatePaths,
			nlohmann::json& outJson,
			std::string* outLoadedPath = nullptr
		);
		static bool OpenJSONFileDialog(HWND hwndOwner, nlohmann::json& outJson);
		static bool SaveJSONFileDialog(
			HWND hwndOwner,
			const std::string& serializedJson,
			const std::vector<std::string>& mirrorWritePaths = {}
		);
		static void WriteTextToPaths(const std::string& content, const std::vector<std::string>& targetPaths);
	};
}
