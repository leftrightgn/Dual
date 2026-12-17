//
// Main.cpp
// Entry point for HEIN_Editor.exe (Dedicated Level Editor Suite)
//

#include "pch.h"
#include "Framework/ApplicationHost.h"
#include "Factory/ActorFactory.h"

// Indicates to hybrid graphics systems to prefer the discrete part by default.
extern "C"
{
	__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

int WINAPI wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow)
{
	HEIN::ApplicationDesc desc;
	desc.windowTitle = L"HEIN Engine - Level Editor";
	desc.windowClassName = L"Direct3D_Win32_HEIN_EditorWindowClass";
	desc.resourceSubdir = L"Dual";
	desc.crashLogFileName = "editor_crash_log.txt";
	desc.isEditorApplication = true;
	desc.startMaximized = true;
	desc.resizableWindow = true;
	desc.onRegisterGameSystems = [](Game&)
	{
		HEIN::ActorFactory::RegisterGameComponents();
	};
	return HEIN::RunApplication(hInstance, lpCmdLine, nCmdShow, desc);
}
