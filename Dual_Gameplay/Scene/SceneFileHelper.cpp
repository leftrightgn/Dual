#include "pch.h"
#include "SceneFileHelper.h"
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
			OutputDebugStringA(("Failed to parse scene JSON (" + filePath.string() + "): ").c_str());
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
		std::string target = "Resources/Data/" + filenameUnderResourcesData;
		if (!fs::exists("Resources", ec) && fs::exists("Dual/Resources", ec))
		{
			target = "Dual/Resources/Data/" + filenameUnderResourcesData;
		}
		fs::create_directories(fs::path(target).parent_path(), ec);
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
		for (const std::string& path : candidatePaths)
		{
			if (!fs::exists(path, ec)) continue;
			if (ParseJSONFile(path, outJson))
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
