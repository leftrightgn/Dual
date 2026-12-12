#pragma once
#include <string>

namespace HEIN
{
	// Lightweight JSON persistence helper for cross-session player progression flags.
	class PlayerProfile
	{
	public:
		static bool HasCompletedTutorial();
		static void SetTutorialCompleted(bool completed);
	};
}
