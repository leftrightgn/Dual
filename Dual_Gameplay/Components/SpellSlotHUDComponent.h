#pragma once
#include "../../External/Engine/Components/IComponent.h"
#include <memory>

namespace HEIN
{
	struct CombatBlackBoard;

	/**
	 * @class SpellSlotHUDComponent
	 * @brief Renders the 2D Elden Ring-style spell quick-slot HUD and procedural slot crests
	 * for any actor whose CombatBlackBoard configures spellLoadout entries.
	 */
	class SpellSlotHUDComponent : public IComponent
	{
	private:
		struct SpellHUDResources;
		std::shared_ptr<SpellHUDResources> m_resources;
		CombatBlackBoard* m_blackboard = nullptr;

	public:
		explicit SpellSlotHUDComponent(Actor* owner);
		~SpellSlotHUDComponent() override = default;

		void Start() override;
		void Update(float /*deltaTime*/) override {}
		bool Is2D() const override { return true; }
		void Draw2D(GameContext& gameContext) override;

		std::string GetComponentName() const override { return "SpellSlotHUDComponent"; }
	};
}
