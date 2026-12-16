#include "pch.h"
#include "SceneFileHelper.h"
#include "../../External/Engine/Assets/AssetRegistry.h"
#include "../../External/Engine/Common/StringUtils.h"
#include <commdlg.h>
#include <filesystem>
#include <fstream>

namespace
{
	bool ParseJSONFile(const std::filesystem::path& filePath, nlohmann::json& outJson)
	{
		std::ifstream file(filePath);
		if (!file.is_open()) return false;

		try
		{
			file.seekg(0, std::ios::end);
			const std::streampos fileSize = file.tellg();
			file.seekg(0, std::ios::beg);
			if (fileSize <= 0) return false;

			nlohmann::json parsed;
			file >> parsed;
			if (parsed.empty()) return false;

			outJson = std::move(parsed);
			return true;
		}
		catch (const std::exception& e)
		{
			OutputDebugStringA(("Failed to parse scene JSON (" + HEIN::StringUtils::PathToUtf8(filePath) + "): ").c_str());
			OutputDebugStringA(e.what());
			OutputDebugStringA("\n");
			return false;
		}
	}
}

namespace HEIN
{
	std::string SceneFileHelper::ResolveDataWritePath(const std::string& filenameUnderResourcesData)
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		const std::string target = AssetRegistry::ResolveWritePath("Resources/Data/" + filenameUnderResourcesData);
		fs::create_directories(StringUtils::Utf8ToPath(target).parent_path(), ec);
		return target;
	}

	bool SceneFileHelper::LoadJSONFromCandidates(
		const std::vector<std::string>& candidatePaths,
		nlohmann::json& outJson,
		std::string* outLoadedPath
	)
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		if (AssetRegistry* registry = AssetRegistry::GetActiveInstance())
		{
			for (const std::string& path : candidatePaths)
			{
				const fs::path resolved = registry->ResolveDiskPath(path);
				if (!resolved.empty() && fs::exists(resolved, ec) && ParseJSONFile(resolved, outJson))
				{
					if (outLoadedPath) *outLoadedPath = StringUtils::PathToUtf8(resolved);
					return true;
				}
			}
		}
		for (const std::string& path : candidatePaths)
		{
			const fs::path candidatePath = StringUtils::Utf8ToPath(path);
			if (!fs::exists(candidatePath, ec)) continue;
			if (ParseJSONFile(candidatePath, outJson))
			{
				if (outLoadedPath) *outLoadedPath = path;
				return true;
			}
		}
		return false;
	}

	bool SceneFileHelper::OpenJSONFileDialog(HWND hwndOwner, nlohmann::json& outJson)
	{
		WCHAR szFile[260] = { 0 };
		OPENFILENAMEW ofn = { 0 };
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = hwndOwner;
		ofn.lpstrFile = szFile;
		ofn.nMaxFile = sizeof(szFile) / sizeof(WCHAR);
		ofn.lpstrFilter = L"JSON Files\0*.json\0Scene Files\0*.Scene\0All Files\0*.*\0";
		ofn.nFilterIndex = 1;
		ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

		if (GetOpenFileNameW(&ofn) != TRUE)
		{
			return false;
		}

		return ParseJSONFile(std::filesystem::path(szFile), outJson);
	}

	bool SceneFileHelper::SaveJSONFileDialog(
		HWND hwndOwner,
		const std::string& serializedJson,
		const std::vector<std::string>& mirrorWritePaths
	)
	{
		WCHAR szFile[260] = { 0 };
		OPENFILENAMEW ofn = { 0 };
		ofn.lStructSize = sizeof(ofn);
		ofn.hwndOwner = hwndOwner;
		ofn.lpstrFile = szFile;
		ofn.nMaxFile = sizeof(szFile) / sizeof(WCHAR);
		ofn.lpstrFilter = L"JSON Files\0*.json\0Scene Files\0*.Scene\0All Files\0*.*\0";
		ofn.nFilterIndex = 1;
		ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
		ofn.lpstrDefExt = L"json";

		if (GetSaveFileNameW(&ofn) != TRUE)
		{
			return false;
		}

		{
			std::ofstream chosenFile(szFile);
			if (chosenFile.is_open())
			{
				chosenFile << serializedJson;
			}
		}

		WriteTextToPaths(serializedJson, mirrorWritePaths);
		return true;
	}

	void SceneFileHelper::WriteTextToPaths(const std::string& content, const std::vector<std::string>& targetPaths)
	{
		for (const std::string& path : targetPaths)
		{
			if (path.empty()) continue;
			std::ofstream file(path);
			if (file.is_open())
			{
				file << content;
			}
		}
	}
}
