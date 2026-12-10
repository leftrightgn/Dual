#pragma once
#include "../../External/Engine/Components/SkinnedModelComponent.h"
#include "../../External/Engine/Entities/Actor.h"

namespace HEIN
{
	class SocketComponent;
	class ActorManager;
	/**
	 * @brief The ActorFactory class handles the creation and initial configuration 
	 * of various game entities (Actors). It abstracts the complexities of assembling
	 * components like models, colliders, rigidbodies, and state machines, providing 
	 * a simple interface to spawn ready-to-use actors into the game world.
	 */
	class ActorFactory
	{
	public:
		static HEIN::ActorID CreateStage(
			ActorManager& actorManager,
			GameContext& gameContext
		);
		static void RegisterGameComponents();

		static void SetupEnemyAI(
			Actor* enemyActor,
			ActorManager* actorManager,
			HEIN::ActorID targetID
		);

		static void PossessVessel(
			Actor* vessel,
			ActorManager& actorManager,
			GameContext* gameContext = nullptr
		);

		static void ReleaseVessel(
			Actor* vessel,
			ActorManager& actorManager,
			bool allowFinishActiveAction = false
		);

		static void SettleReleasedVesselDormant(
			Actor* vessel,
			ActorManager& actorManager
		);
	};

}
